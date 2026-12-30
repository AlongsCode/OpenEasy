//! SDL2_mixer is optional. Keep all mixer objects and borrowed input buffers
//! on one worker. Only a playback request may open the audio device.
use std::ffi::{c_char, c_void, CString};
use std::sync::{mpsc, Mutex, OnceLock};
use std::time::Duration;

type Ptr = *mut c_void;
struct Mixer {
    open: unsafe extern "C" fn(i32, u16, i32, i32) -> i32,
    close: unsafe extern "C" fn(),
    load: unsafe extern "C" fn(*const c_char) -> Ptr,
    rw: unsafe extern "C" fn(*const c_void, i32) -> Ptr,
    load_rw: unsafe extern "C" fn(Ptr, i32) -> Ptr,
    free: unsafe extern "C" fn(Ptr),
    play: unsafe extern "C" fn(Ptr, i32) -> i32,
    halt: unsafe extern "C" fn() -> i32,
    playing: unsafe extern "C" fn() -> i32,
    pause: unsafe extern "C" fn(),
    resume: unsafe extern "C" fn(),
    paused: unsafe extern "C" fn() -> i32,
}

fn mixer() -> Option<&'static Mixer> {
    static API: OnceLock<Option<Mixer>> = OnceLock::new();
    API.get_or_init(|| unsafe {
        let module = libc::dlopen(
            c"libSDL2_mixer-2.0.so.0".as_ptr(),
            libc::RTLD_NOW | libc::RTLD_LOCAL,
        );
        if module.is_null() {
            return None;
        }
        // Keep the provider loaded for the lifetime of its cached functions.
        macro_rules! symbol {
            ($name:expr) => {{
                let ptr = libc::dlsym(module, $name.as_ptr());
                if ptr.is_null() {
                    libc::dlclose(module);
                    return None;
                }
                std::mem::transmute(ptr)
            }};
        }
        Some(Mixer {
            open: symbol!(c"Mix_OpenAudio"),
            close: symbol!(c"Mix_CloseAudio"),
            load: symbol!(c"Mix_LoadMUS"),
            rw: symbol!(c"SDL_RWFromConstMem"),
            load_rw: symbol!(c"Mix_LoadMUS_RW"),
            free: symbol!(c"Mix_FreeMusic"),
            play: symbol!(c"Mix_PlayMusic"),
            halt: symbol!(c"Mix_HaltMusic"),
            playing: symbol!(c"Mix_PlayingMusic"),
            pause: symbol!(c"Mix_PauseMusic"),
            resume: symbol!(c"Mix_ResumeMusic"),
            paused: symbol!(c"Mix_PausedMusic"),
        })
    })
    .as_ref()
}

pub(crate) enum Source {
    File(String),
    Memory(Vec<u8>),
}
impl Source {
    fn load(&self, api: &Mixer) -> Option<Ptr> {
        let song = match self {
            Self::File(path) => {
                let path = CString::new(path.as_bytes()).ok()?;
                unsafe { (api.load)(path.as_ptr()) }
            }
            Self::Memory(bytes) => {
                let len = i32::try_from(bytes.len()).ok()?;
                let rw = unsafe { (api.rw)(bytes.as_ptr().cast(), len) };
                if rw.is_null() {
                    return None;
                }
                // SDL owns the stream, the playlist owns the bytes until FreeMusic.
                unsafe { (api.load_rw)(rw, 1) }
            }
        };
        (!song.is_null()).then_some(song)
    }
}

enum Control {
    Stop,
    Pause(bool),
    State(mpsc::Sender<i32>),
}
struct Player {
    mp3: bool,
    tx: mpsc::Sender<Control>,
    thread: std::thread::JoinHandle<()>,
}
static PLAYER: Mutex<Option<Player>> = Mutex::new(None);
fn stop_locked(slot: &mut Option<Player>) {
    if let Some(player) = slot.take() {
        let _ = player.tx.send(Control::Stop);
        let _ = player.thread.join();
    }
}
pub(super) fn stop(mp3_only: bool) {
    let mut slot = PLAYER.lock().unwrap_or_else(|e| e.into_inner());
    if !mp3_only || slot.as_ref().is_some_and(|p| p.mp3) {
        stop_locked(&mut slot)
    }
}
pub(super) fn pause(yes: bool) {
    let slot = PLAYER.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(p) = slot.as_ref().filter(|p| p.mp3) {
        let _ = p.tx.send(Control::Pause(yes));
    }
}
pub(super) fn state() -> i32 {
    let slot = PLAYER.lock().unwrap_or_else(|e| e.into_inner());
    let Some(p) = slot.as_ref().filter(|p| p.mp3) else {
        return 0;
    };
    let (tx, rx) = mpsc::channel();
    if p.tx.send(Control::State(tx)).is_err() {
        return 0;
    }
    rx.recv().unwrap_or(0)
}

pub(crate) fn play(sources: Vec<Source>, count: i32, gap_ms: u64, mp3: bool) -> bool {
    crate::runtime::core_app::register_teardown_hook(super::media::stop_all);
    if sources.is_empty() || count == 0 || count < -1 {
        return false;
    }
    let Some(api) = mixer() else { return false };
    let mut slot = PLAYER.lock().unwrap_or_else(|e| e.into_inner());
    stop_locked(&mut slot);
    let (tx, rx) = mpsc::channel();
    let (ready, started) = mpsc::channel();
    let Ok(thread) = std::thread::Builder::new()
        .name("ert-audio".into())
        .spawn(move || unsafe {
            if (api.open)(44100, 0x8010, 2, 1024) != 0 {
                return;
            }
            let mut first = true;
            let mut remaining = count;
            'playlist: loop {
                for src in &sources {
                    if !first
                        && gap_ms != 0
                        && !matches!(
                            rx.recv_timeout(Duration::from_millis(gap_ms)),
                            Err(mpsc::RecvTimeoutError::Timeout)
                        )
                    {
                        break 'playlist;
                    }
                    let Some(song) = src.load(api) else {
                        break 'playlist;
                    };
                    if (api.play)(song, 0) != 0 {
                        (api.free)(song);
                        break 'playlist;
                    }
                    if first {
                        let _ = ready.send(true);
                        first = false;
                    }
                    let mut stopped = false;
                    while (api.playing)() != 0 {
                        match rx.recv_timeout(Duration::from_millis(15)) {
                            Ok(Control::State(reply)) => {
                                let _ = reply.send(if (api.paused)() != 0 { -1 } else { 1 });
                            }
                            Ok(Control::Pause(true)) => (api.pause)(),
                            Ok(Control::Pause(false)) => (api.resume)(),
                            Err(mpsc::RecvTimeoutError::Timeout) => {}
                            _ => {
                                stopped = true;
                                break;
                            }
                        }
                    }
                    (api.halt)();
                    (api.free)(song);
                    if stopped {
                        break 'playlist;
                    }
                }
                if remaining > 0 {
                    remaining -= 1;
                }
                if remaining == 0 {
                    break;
                }
            }
            (api.close)();
        })
    else {
        return false;
    };
    if started.recv().is_err() {
        let _ = thread.join();
        return false;
    }
    *slot = Some(Player { mp3, tx, thread });
    true
}
impl From<String> for Source {
    fn from(value: String) -> Self {
        Self::File(value)
    }
}
