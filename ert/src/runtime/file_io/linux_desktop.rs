//! Optional system queries only. No windows, event loop or GUI service.
use std::ffi::{c_char, c_ulong, c_void};
use std::io::Write;
use std::process::{Command, Stdio};
use std::sync::OnceLock;

type Display = *mut c_void;
type Window = c_ulong;
type Metric = unsafe extern "C" fn(Display, i32) -> i32;

struct X11 {
    open: unsafe extern "C" fn(*const c_char) -> Display,
    close: unsafe extern "C" fn(Display) -> i32,
    screen: unsafe extern "C" fn(Display) -> i32,
    width: Metric,
    height: Metric,
    depth: Metric,
    root: unsafe extern "C" fn(Display, i32) -> Window,
    pointer: unsafe extern "C" fn(
        Display,
        Window,
        *mut Window,
        *mut Window,
        *mut i32,
        *mut i32,
        *mut i32,
        *mut i32,
        *mut u32,
    ) -> i32,
    atom: unsafe extern "C" fn(Display, *const c_char, i32) -> c_ulong,
    owner: unsafe extern "C" fn(Display, c_ulong, Window, c_ulong) -> i32,
}

fn have(key: &str) -> bool {
    std::env::var_os(key).is_some_and(|v| !v.is_empty())
}
fn display<T>(query: impl FnOnce(&X11, Display, i32) -> T) -> Option<T> {
    if !have("DISPLAY") {
        return None;
    }
    static X: OnceLock<Option<X11>> = OnceLock::new();
    let x = X
        .get_or_init(|| unsafe {
            let h = libc::dlopen(c"libX11.so.6".as_ptr(), libc::RTLD_NOW | libc::RTLD_LOCAL);
            if h.is_null() {
                return None;
            }
            macro_rules! symbol {
                ($name:expr) => {{
                    let p = libc::dlsym(h, $name.as_ptr());
                    if p.is_null() {
                        libc::dlclose(h);
                        return None;
                    }
                    std::mem::transmute(p)
                }};
            }
            let init: unsafe extern "C" fn() -> i32 = symbol!(c"XInitThreads");
            if init() == 0 {
                libc::dlclose(h);
                return None;
            }
            Some(X11 {
                open: symbol!(c"XOpenDisplay"),
                close: symbol!(c"XCloseDisplay"),
                screen: symbol!(c"XDefaultScreen"),
                width: symbol!(c"XDisplayWidth"),
                height: symbol!(c"XDisplayHeight"),
                depth: symbol!(c"XDefaultDepth"),
                root: symbol!(c"XRootWindow"),
                pointer: symbol!(c"XQueryPointer"),
                atom: symbol!(c"XInternAtom"),
                owner: symbol!(c"XSetSelectionOwner"),
            })
        })
        .as_ref()?;
    unsafe {
        let d = (x.open)(std::ptr::null());
        if d.is_null() {
            return None;
        }
        let result = query(x, d, (x.screen)(d));
        (x.close)(d);
        Some(result)
    }
}
pub(super) fn width() -> i32 {
    display(|x, d, s| unsafe { (x.width)(d, s) }).unwrap_or(0)
}
pub(super) fn height() -> i32 {
    display(|x, d, s| unsafe { (x.height)(d, s) }).unwrap_or(0)
}
pub(super) fn colors() -> i32 {
    display(|x, d, s| unsafe { 1i32.checked_shl((x.depth)(d, s) as u32).unwrap_or(0) }).unwrap_or(0)
}
pub(super) fn cursor() -> Option<(i32, i32)> {
    display(|x, d, s| unsafe {
        let (mut root, mut sub, mut a, mut b, mut c, mut e, mut mask) = (0, 0, 0, 0, 0, 0, 0);
        let ok = (x.pointer)(
            d,
            (x.root)(d, s),
            &mut root,
            &mut sub,
            &mut a,
            &mut b,
            &mut c,
            &mut e,
            &mut mask,
        );
        (ok != 0).then_some((a, b))
    })
    .flatten()
}

fn wayland() -> bool {
    have("WAYLAND_DISPLAY")
        && std::path::Path::new("/usr/bin/wl-copy").is_file()
        && std::path::Path::new("/usr/bin/wl-paste").is_file()
}

fn clipboard(read: bool) -> Option<Command> {
    let mut cmd = if wayland() {
        if read {
            let mut c = Command::new("/usr/bin/wl-paste");
            c.args(["--no-newline", "--type", "text"]);
            c
        } else {
            let mut c = Command::new("/usr/bin/wl-copy");
            c.args(["--type", "text/plain;charset=utf-8"]);
            c
        }
    } else if have("DISPLAY") {
        let mut c = Command::new("/usr/bin/xclip");
        c.args(["-selection", "clipboard", if read { "-out" } else { "-in" }]);
        c
    } else {
        return None;
    };
    cmd.stderr(Stdio::null());
    Some(cmd)
}
pub(super) fn read() -> Option<String> {
    let out = clipboard(true)?.output().ok()?;
    out.status
        .success()
        .then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}
pub(super) fn write(text: &str) -> bool {
    let Some(mut cmd) = clipboard(false) else {
        return false;
    };
    let Ok(mut child) = cmd.stdin(Stdio::piped()).stdout(Stdio::null()).spawn() else {
        return false;
    };
    let written = child
        .stdin
        .take()
        .is_some_and(|mut p| p.write_all(text.as_bytes()).is_ok());
    child.wait().is_ok_and(|s| s.success()) && written
}
pub(super) fn clear() {
    if wayland() {
        let _ = Command::new("/usr/bin/wl-copy")
            .arg("--clear")
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .status();
    } else {
        display(|x, d, _| unsafe {
            let atom = (x.atom)(d, c"CLIPBOARD".as_ptr(), 1);
            if atom != 0 {
                (x.owner)(d, atom, 0, 0);
            }
        });
    }
}
