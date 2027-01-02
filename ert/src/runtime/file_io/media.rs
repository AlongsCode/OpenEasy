use super::*;

/// Active MP3 playback state: `0` = stopped, `1` = playing, `-1` = paused.
#[cfg(windows)]
static MP3_STATE: AtomicI32 = AtomicI32::new(0);
#[cfg(windows)]
static MIDI_ACTIVE: AtomicI32 = AtomicI32::new(0);
#[cfg(windows)]
static SOUND_MEM: OnceLock<Mutex<Vec<u8>>> = OnceLock::new();

#[cfg(windows)]
type FnPlaySoundW = unsafe extern "system" fn(*const u16, *mut c_void, u32) -> i32;
#[cfg(windows)]
type FnMciSendStringW =
    unsafe extern "system" fn(*const u16, *mut u16, u32, *mut c_void) -> u32;

#[cfg(windows)]
struct WinMmProcs {
    play_sound: Option<FnPlaySoundW>,
    mci_send: Option<FnMciSendStringW>,
}

#[cfg(windows)]
static WINMM_PROCS: OnceLock<WinMmProcs> = OnceLock::new();

#[cfg(windows)]
fn winmm() -> &'static WinMmProcs {
    WINMM_PROCS.get_or_init(|| unsafe {
        crate::runtime::core_app::register_teardown_hook(stop_all);
        let hmod = win_api::load_library_w("winmm.dll");
        if hmod.is_null() {
            return WinMmProcs {
                play_sound: None,
                mci_send: None,
            };
        }
        let p1 = win_api::get_proc_address(hmod, b"PlaySoundW\0");
        let p2 = win_api::get_proc_address(hmod, b"mciSendStringW\0");
        WinMmProcs {
            play_sound: if p1.is_null() {
                None
            } else {
                Some(core::mem::transmute::<*mut c_void, FnPlaySoundW>(p1))
            },
            mci_send: if p2.is_null() {
                None
            } else {
                Some(core::mem::transmute::<*mut c_void, FnMciSendStringW>(p2))
            },
        }
    })
}

#[cfg(windows)]
fn mci_cmd(cmd: &str) -> Result<String, u32> {
    let Some(f) = winmm().mci_send else {
        return Err(1);
    };
    let w = edk::ui::to_wide_nul(cmd);
    let mut buf = [0u16; 256];
    let err = unsafe { f(w.as_ptr(), buf.as_mut_ptr(), buf.len() as u32, ptr::null_mut()) };
    if err == 0 {
        Ok(edk::ui::from_wide(&buf))
    } else {
        Err(err)
    }
}

pub fn play_music_file(path: &str, loop_play: bool) -> bool {
    if path.is_empty() || !Path::new(path).exists() {
        return false;
    }
    #[cfg(windows)]
    {
        let lower = path.to_ascii_lowercase();
        if lower.ends_with(".mid") || lower.ends_with(".midi") {
            let _ = mci_cmd("close oe_mid");
            let open_cmd = format!("open \"{path}\" type sequencer alias oe_mid");
            if mci_cmd(&open_cmd).is_err() {
                return false;
            }
            let play_cmd = if loop_play {
                "play oe_mid repeat"
            } else {
                "play oe_mid"
            };
            if mci_cmd(play_cmd).is_ok() {
                MIDI_ACTIVE.store(1, Ordering::Release);
                return true;
            }
            return false;
        }
        let Some(ps) = winmm().play_sound else {
            return false;
        };
        const SND_ASYNC: u32 = 0x0001;
        const SND_NODEFAULT: u32 = 0x0002;
        const SND_LOOP: u32 = 0x0008;
        const SND_FILENAME: u32 = 0x0002_0000;
        let flags = SND_FILENAME | SND_ASYNC | SND_NODEFAULT | if loop_play { SND_LOOP } else { 0 };
        let w = edk::ui::to_wide_nul(path);
        unsafe { ps(w.as_ptr(), ptr::null_mut(), flags) != 0 }
    }
    #[cfg(target_os = "linux")]
    {
        linux_audio::play(vec![linux_audio::Source::File(path.to_owned())], if loop_play { -1 } else { 1 }, 0, false)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (path, loop_play);
        false
    }
}

pub fn play_music_bytes(data: &[u8], loop_play: bool) -> bool {
    if data.is_empty() {
        return false;
    }
    #[cfg(windows)]
    {
        // MIDI header ("MThd") -> write temp .mid and play via MCI
        if data.len() >= 4 && &data[..4] == b"MThd" {
            let tmp = disk::get_temp_file_name(None);
            if tmp.is_empty() || std::fs::write(&tmp, data).is_err() {
                return false;
            }
            let _ = mci_cmd("close oe_mid");
            let open_cmd = format!("open \"{tmp}\" type sequencer alias oe_mid");
            if mci_cmd(&open_cmd).is_err() {
                return false;
            }
            let play_cmd = if loop_play {
                "play oe_mid repeat"
            } else {
                "play oe_mid"
            };
            if mci_cmd(play_cmd).is_ok() {
                MIDI_ACTIVE.store(1, Ordering::Release);
                return true;
            }
            return false;
        }
        let Some(ps) = winmm().play_sound else {
            return false;
        };
        let lock = SOUND_MEM.get_or_init(|| Mutex::new(Vec::new()));
        let mut guard = lock.lock().unwrap_or_else(|e| e.into_inner());
        // Stop previous memory sound before freeing old buffer
        unsafe {
            let _ = ps(ptr::null(), ptr::null_mut(), 0);
        }
        *guard = data.to_vec();
        const SND_ASYNC: u32 = 0x0001;
        const SND_NODEFAULT: u32 = 0x0002;
        const SND_MEMORY: u32 = 0x0004;
        const SND_LOOP: u32 = 0x0008;
        let flags = SND_MEMORY | SND_ASYNC | SND_NODEFAULT | if loop_play { SND_LOOP } else { 0 };
        unsafe { ps(guard.as_ptr() as *const u16, ptr::null_mut(), flags) != 0 }
    }
    #[cfg(target_os = "linux")]
    {
        linux_audio::play(vec![linux_audio::Source::Memory(data.to_vec())], if loop_play { -1 } else { 1 }, 0, false)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (data, loop_play);
        false
    }
}

pub fn play_midi_items(count: i32, items: &[String]) {
    if count == 0 || items.is_empty() {
        return;
    }
    #[cfg(windows)]
    {
        let _ = mci_cmd("close oe_mid");
        let first = &items[0];
        let open_cmd = format!("open \"{first}\" type sequencer alias oe_mid");
        if mci_cmd(&open_cmd).is_ok() {
            let play_cmd = if count < 0 {
                "play oe_mid repeat"
            } else {
                "play oe_mid"
            };
            let _ = mci_cmd(play_cmd);
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (count, items);
    }
}

pub fn play_mp3(count: i32, files: &[String]) {
    stop_mp3();
    if count == 0 || files.is_empty() {
        return;
    }
    #[cfg(windows)]
    {
        let first = &files[0];
        if !Path::new(first).exists() {
            return;
        }
        let open_cmd = format!("open \"{first}\" type mpegvideo alias oe_mp3");
        if mci_cmd(&open_cmd).is_ok() {
            let play_cmd = if count < 0 {
                "play oe_mp3 repeat"
            } else {
                "play oe_mp3"
            };
            if mci_cmd(play_cmd).is_ok() {
                MP3_STATE.store(1, Ordering::Release);
            }
        }
    }
    #[cfg(target_os = "linux")]
    {
        linux_audio::play(files.iter().cloned().map(linux_audio::Source::File).collect(), count, 0, true);
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = (count, files);
    }
}

pub fn sync_play_mp3(path: &str, start_pct: i32) {
    stop_mp3();
    if path.is_empty() || !Path::new(path).exists() {
        return;
    }
    #[cfg(windows)]
    {
        let open_cmd = format!("open \"{path}\" type mpegvideo alias oe_mp3");
        if mci_cmd(&open_cmd).is_err() {
            return;
        }
        let _ = mci_cmd("set oe_mp3 time format milliseconds");
        if start_pct > 0 {
            let pct = start_pct.clamp(0, 100) as i64;
            if let Ok(len_str) = mci_cmd("status oe_mp3 length") {
                if let Ok(total_ms) = len_str.trim().parse::<i64>() {
                    let start_ms = (total_ms * pct) / 100;
                    let _ = mci_cmd(&format!("seek oe_mp3 to {start_ms}"));
                }
            }
        }
        if mci_cmd("play oe_mp3").is_ok() {
            MP3_STATE.store(1, Ordering::Release);
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (path, start_pct);
    }
}

pub fn pause_mp3() {
    #[cfg(target_os = "linux")]
    linux_audio::pause(true);
    #[cfg(windows)]
    {
        if MP3_STATE.load(Ordering::Acquire) == 1 && mci_cmd("pause oe_mp3").is_ok() {
            MP3_STATE.store(-1, Ordering::Release);
        }
    }
}

pub fn unpause_mp3() {
    #[cfg(target_os = "linux")]
    linux_audio::pause(false);
    #[cfg(windows)]
    {
        if MP3_STATE.load(Ordering::Acquire) == -1 && mci_cmd("resume oe_mp3").is_ok() {
            MP3_STATE.store(1, Ordering::Release);
        }
    }
}

pub fn get_mp3_state() -> i32 {
    #[cfg(windows)]
    {
        if MP3_STATE.load(Ordering::Acquire) == 0 {
            return 0;
        }
        if let Ok(mode) = mci_cmd("status oe_mp3 mode") {
            let m = mode.trim().to_ascii_lowercase();
            if m == "playing" {
                MP3_STATE.store(1, Ordering::Release);
                return 1;
            } else if m == "paused" {
                MP3_STATE.store(-1, Ordering::Release);
                return -1;
            } else {
                MP3_STATE.store(0, Ordering::Release);
                return 0;
            }
        }
        0
    }
    #[cfg(target_os = "linux")]
    {
        linux_audio::state()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        0
    }
}

pub fn stop_mp3() {
    #[cfg(target_os = "linux")]
    linux_audio::stop(true);
    #[cfg(windows)]
    {
        if MP3_STATE.swap(0, Ordering::AcqRel) != 0 {
            let _ = mci_cmd("stop oe_mp3");
            let _ = mci_cmd("close oe_mp3");
        }
    }
}

pub fn stop_all() {
    #[cfg(target_os = "linux")]
    linux_audio::stop(false);
    #[cfg(windows)]
    {
        // Never dynamically load `winmm.dll` during shutdown/DllMain(DLL_PROCESS_DETACH)
        // if no media playback API was ever invoked (avoids OS loader-lock deadlock).
        let Some(procs) = WINMM_PROCS.get() else {
            return;
        };
        if let Some(ps) = procs.play_sound {
            unsafe {
                let _ = ps(ptr::null(), ptr::null_mut(), 0);
            }
        }
        if let Some(lock) = SOUND_MEM.get() {
            if let Ok(mut g) = lock.lock() {
                g.clear();
            }
        }
        if MIDI_ACTIVE.swap(0, Ordering::AcqRel) != 0 {
            let _ = mci_cmd("stop oe_mid");
            let _ = mci_cmd("close oe_mid");
        }
        stop_mp3();
    }
}
