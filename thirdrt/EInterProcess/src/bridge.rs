//! Easy command semantics shared by both platforms.
use crate::os::{MailClient, MailServer, Mapping, Pipe, View};
use crate::registry::{lock, Registry};
use edk::abi::*;
use edk::marshal::{FromArg, IntoRet};
use std::cell::Cell;
use std::ptr;
use std::sync::Mutex;
use std::time::{Duration, Instant};

static PIPES: Registry<Pipe> = Registry::new();
static SERVERS: Registry<MailServer> = Registry::new();
static CLIENTS: Registry<MailClient> = Registry::new();
static FILES: Registry<Mutex<FileState>> = Registry::new();

pub const MAX_MAIL: usize = 424;

fn register_pipe(value: Option<Pipe>) -> i32 {
    value.map_or(0, |pipe| {
        let handle = pipe.native_id();
        PIPES.add(pipe, handle)
    })
}

pub fn create_pipe(name: &str) -> i32 {
    if name.is_empty() {
        return 0;
    }
    register_pipe(Pipe::create(name))
}
pub fn connect(name: &str, timeout: i32) -> i32 {
    if name.is_empty() || timeout < -1 {
        return 0;
    }
    register_pipe(Pipe::connect(name, timeout))
}
pub fn listen(id: i32) -> bool {
    PIPES.get(id).is_some_and(|p| p.listen())
}
pub fn read_pipe(id: i32, out: edk::ByRef<'_, edk::Bytes>) -> bool {
    if out.is_null() {
        return false;
    }
    if let Some(data) = PIPES.get(id).and_then(|p| p.read()) {
        out.set(edk::Bytes(data));
        return true;
    }
    false
}
pub fn write_pipe(id: i32, data: &[u8]) -> i32 {
    PIPES.get(id).map_or(0, |p| p.write(data))
}
pub fn disconnect(id: i32) {
    let Some(p) = PIPES.get(id) else {
        return;
    };
    if p.is_server() {
        p.disconnect();
    } else if let Some(removed) = PIPES.take(id) {
        removed.close();
    } else {
        p.close();
    }
}
pub fn close_pipe(id: i32) {
    if let Some(p) = PIPES.take(id) {
        p.close();
    }
}

struct FileState {
    // Unmap the view before releasing the named object.
    view: Option<View>,
    map: Mapping,
}

impl FileState {
    fn map(&mut self, start: i64, size: i32) -> bool {
        if start < 0 || start % 65536 != 0 || size < 0 {
            return false;
        }
        let Some(new) = self.map.view(start as u64, size as usize) else {
            return false;
        };
        self.view = Some(new);
        true
    }

    // The view is owned and locked throughout this operation. Never construct
    // a borrowed Rust slice over storage writable by a different process.
    fn region(&self, start: i64, len: usize) -> Option<*mut u8> {
        let pos = usize::try_from(start).ok()?;
        let view = self.view.as_ref()?;
        if pos.checked_add(len)? > view.len() {
            return None;
        }
        Some(unsafe { view.as_mut_ptr().add(pos) })
    }

    fn read(&self, start: i64, count: i32) -> Option<Vec<u8>> {
        let len = usize::try_from(count).ok()?;
        let p = self.region(start, len)?;
        let mut data = Vec::new();
        data.try_reserve_exact(len).ok()?;
        unsafe {
            ptr::copy_nonoverlapping(p, data.as_mut_ptr(), len);
            data.set_len(len);
        }
        Some(data)
    }
    fn write(&self, start: i64, data: &[u8]) -> bool {
        let Some(p) = self.region(start, data.len()) else {
            return false;
        };
        unsafe {
            ptr::copy_nonoverlapping(data.as_ptr(), p, data.len());
        }
        true
    }
}

pub enum Member {
    ServerInit,
    ServerCreate,
    ServerRead,
    ServerClose,
    ClientInit,
    ClientCreate,
    ClientWrite,
    ClientClose,
    MapInit,
    MapCreate,
    MapOpen,
    MapView,
    MapRead,
    MapWrite,
    MapUnview,
    MapClose,
}

fn arg<'a, T: FromArg<'a>>(args: &'a [MDataInf], i: i32) -> T {
    unsafe { T::from_arg(args.as_ptr().cast_mut(), args.len() as i32, i) }
}

// EDK supplies either the record or a pointer to the variable holding it.
fn receiver(args: &[MDataInf]) -> Option<*mut i32> {
    let value = *args.first()?;
    unsafe {
        let p = if value.dt_data_type & DT_IS_VAR != 0 {
            let pp = value.value.pp_compound_data;
            if pp.is_null() {
                return None;
            }
            pp.read_unaligned()
        } else {
            value.value.compound_data
        };
        (!p.is_null()).then_some(p.cast())
    }
}
fn output(args: &[MDataInf], index: i32, data: Option<Vec<u8>>) -> bool {
    let Some(bytes) = data else { return false };
    let out: edk::ByRef<'_, edk::Bytes> = arg(args, index);
    if out.is_null() {
        return false;
    }
    out.set(edk::Bytes(bytes));
    true
}

fn throttle_missing_server_poll() {
    thread_local! {
        static STATE: Cell<(Option<Instant>, u32)> = const { Cell::new((None, 0)) };
    }
    let now = Instant::now();
    let sleep = STATE.with(|cell| {
        let (last, streak) = cell.get();
        let next = if last.is_some_and(|t| now.saturating_duration_since(t) < Duration::from_millis(20)) {
            streak.saturating_add(1)
        } else {
            1
        };
        cell.set((Some(now), next));
        next >= 4
    });
    if sleep {
        std::thread::sleep(Duration::from_millis(15));
    }
}

pub fn invoke(cmd: Member, ret: *mut MDataInf, args: &[MDataInf]) {
    use Member::*;
    let Some(slot) = receiver(args) else {
        if let Some(out) = unsafe { ret.as_mut() } {
            *out = MDataInf::zeroed();
        }
        return;
    };
    let set = |v| unsafe { slot.write_unaligned(v) };
    if matches!(cmd, ServerInit | ClientInit | MapInit) {
        set(0);
        return;
    }
    let id = unsafe { slot.read_unaligned() };
    let ok = match cmd {
        ServerInit | ClientInit | MapInit => unreachable!(),
        ServerClose => {
            set(0);
            if let Some(old) = SERVERS.take(id) {
                old.close();
            }
            return;
        }
        ClientClose => {
            set(0);
            if let Some(old) = CLIENTS.take(id) {
                old.close();
            }
            return;
        }
        MapClose => {
            set(0);
            FILES.close(id);
            return;
        }
        ServerCreate => {
            if let Some(old) = SERVERS.take(id) {
                old.close();
            }
            let name: &str = arg(args, 1);
            let new = if name.is_empty() {
                None
            } else {
                MailServer::create(name)
            };
            let key = new.map_or(0, |s| SERVERS.add(s, None));
            set(key);
            key != 0
        }
        ServerRead => {
            if let Some(server) = SERVERS.get(id) {
                output(args, 1, server.read())
            } else {
                throttle_missing_server_poll();
                false
            }
        }
        ClientCreate => {
            if let Some(old) = CLIENTS.take(id) {
                old.close();
            }
            let host: &str = arg(args, 1);
            let name: &str = arg(args, 2);
            let new = if host.is_empty() || name.is_empty() {
                None
            } else {
                MailClient::open(host, name)
            };
            let key = new.map_or(0, |c| CLIENTS.add(c, None));
            set(key);
            key != 0
        }
        ClientWrite => {
            let bytes: &[u8] = arg(args, 1);
            bytes.len() <= MAX_MAIL && CLIENTS.get(id).is_some_and(|c| c.write(bytes))
        }
        MapCreate | MapOpen => {
            FILES.close(id);
            let map = if matches!(cmd, MapOpen) {
                Mapping::open(arg(args, 1))
            } else {
                let size: i64 = arg(args, 3);
                let name: Option<&str> = arg(args, 4);
                if size < 0 {
                    None
                } else {
                    Mapping::create(
                        arg(args, 1),
                        arg(args, 2),
                        size as u64,
                        name.filter(|s| !s.is_empty()),
                    )
                }
            };
            let key = map.map_or(0, |map| {
                FILES.add(Mutex::new(FileState { view: None, map }), None)
            });
            set(key);
            key != 0
        }
        MapView => FILES
            .get(id)
            .is_some_and(|f| lock(&f).map(arg(args, 1), arg(args, 2))),
        MapRead => output(
            args,
            3,
            FILES
                .get(id)
                .and_then(|f| lock(&f).read(arg(args, 1), arg(args, 2))),
        ),
        MapWrite => FILES
            .get(id)
            .is_some_and(|f| lock(&f).write(arg(args, 1), arg(args, 2))),
        MapUnview => FILES
            .get(id)
            .is_some_and(|f| lock(&f).view.take().is_some()),
    };
    if let Some(out) = unsafe { ret.as_mut() } {
        unsafe { ok.into_ret(out) };
    }
}
