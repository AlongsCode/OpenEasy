//! Shared event and lifetime rules. Never keep a registry borrow while calling
//! the toolkit or application: both can synchronously re-enter this service.
#[cfg(windows)]
use super::edk_abi;
use super::platform::{self, Widget};
use crate::runtime::ffi_guard::{guard_or, guard_void};
use edk_abi::gui::*;
use std::cell::RefCell;
use std::collections::HashMap;
use std::ffi::{c_char, c_void, CStr};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};

struct Session {
    callback: Callback,
    user: *mut c_void,
    widgets: HashMap<GuiId, (GuiId, Widget)>,
    closing: Vec<GuiId>,
    stopping: bool,
}

thread_local! {
    static SESSION: RefCell<Option<Session>> = const { RefCell::new(None) };
}
static RUNNING: AtomicBool = AtomicBool::new(false);
static NEXT: AtomicUsize = AtomicUsize::new(1);

fn session<T>(f: impl FnOnce(&mut Session) -> T) -> Option<T> {
    SESSION.with(|slot| slot.borrow_mut().as_mut().map(f))
}

fn widget(id: GuiId) -> Option<Widget> {
    session(|s| s.widgets.get(&id).map(|entry| entry.1))
        .flatten()
        .filter(|w| w.valid())
}
fn notify(id: GuiId, event: u32) -> bool {
    let Some((cb, user, false)) = session(|s| (s.callback, s.user, s.stopping)) else {
        return false;
    };
    unsafe { cb(user, id, event) != 0 }
}
pub fn ready() {
    notify(0, READY);
    if session(|s| s.widgets.is_empty()) == Some(true) {
        unsafe { quit() };
    }
}
pub fn click(id: GuiId) {
    if widget(id).is_some_and(|w| w.is_button()) {
        notify(id, CLICK);
    }
}
pub fn allow_close(id: GuiId) -> bool {
    let first = session(|s| {
        if s.closing.contains(&id) || !s.widgets.contains_key(&id) {
            return false;
        }
        s.closing.push(id);
        true
    });
    if first != Some(true) {
        return false;
    }
    let allow = notify(id, CLOSING);
    session(|s| s.closing.retain(|&v| v != id));
    // A close handler may already have destroyed the frame.
    allow && widget(id).is_some()
}

#[cfg(windows)]
pub fn frames() -> Vec<Widget> {
    session(|s| {
        s.widgets
            .values()
            .filter_map(|(p, w)| (*p == 0).then_some(*w))
            .collect()
    })
    .unwrap_or_default()
}
#[cfg(windows)]
pub fn on_last_close() {
    if frames().is_empty() {
        unsafe { quit() };
    }
}

pub fn forget(id: GuiId) {
    session(|s| {
        s.widgets.remove(&id);
        s.widgets.retain(|_, (parent, _)| *parent != id);
    });
}

unsafe extern "system" fn run(callback: Option<Callback>, user: *mut c_void) -> i32 {
    guard_or(0, || {
        let Some(callback) = callback else { return 0 };
        if RUNNING.swap(true, Ordering::AcqRel) {
            return 0;
        }
        struct SessionReset;
        impl Drop for SessionReset {
            fn drop(&mut self) {
                SESSION.with(|slot| {
                    if let Ok(mut s) = slot.try_borrow_mut() {
                        s.take();
                    }
                });
                RUNNING.store(false, Ordering::Release);
            }
        }
        let _reset = SessionReset;
        SESSION.with(|slot| {
            *slot.borrow_mut() = Some(Session {
                callback,
                user,
                widgets: HashMap::new(),
                closing: Vec::new(),
                stopping: false,
            })
        });
        platform::event_loop().into()
    })
}

fn rect_ok(r: Rect) -> bool {
    r.width > 0
        && r.height > 0
        && r.width <= 32767
        && r.height <= 32767
        && r.x.checked_add(r.width).is_some()
        && r.y.checked_add(r.height).is_some()
}
unsafe extern "system" fn create(kind: u32, parent: GuiId, r: Rect, name: *const c_char) -> GuiId {
    guard_or(0, || {
        if session(|s| s.stopping) != Some(false) || !rect_ok(r) || name.is_null() {
            return 0;
        }
        let Ok(name) = CStr::from_ptr(name).to_str() else {
            return 0;
        };
        let owner = match kind {
            FRAME if parent == 0 => None,
            BUTTON | LABEL | EDIT if parent != 0 => {
                let Some(w) = widget(parent).filter(|w| w.is_frame()) else {
                    return 0;
                };
                Some(w)
            }
            _ => return 0,
        };
        // RUNNING admits just one UI thread. Reserve before calling into native code.
        let id = NEXT.load(Ordering::Relaxed);
        let Some(next) = id.checked_add(1) else {
            return 0;
        };
        NEXT.store(next, Ordering::Relaxed);
        let Some(w) = platform::create(id, kind, owner, r, name) else {
            return 0;
        };
        if !w.valid() {
            return 0;
        }
        session(|s| s.widgets.insert(id, (parent, w)));
        id
    })
}
unsafe extern "system" fn set_text(id: GuiId, text: *const c_char) -> i32 {
    guard_or(0, || {
        if text.is_null() {
            return 0;
        }
        let (Some(w), Ok(text)) = (widget(id), CStr::from_ptr(text).to_str()) else {
            return 0;
        };
        w.set_text(text).into()
    })
}
unsafe extern "system" fn copy_text(id: GuiId, buf: *mut c_char, len: usize) -> usize {
    guard_or(0, || {
        let Some(text) = widget(id).map(|w| w.text()) else {
            return 0;
        };
        let required = text.len() + 1;
        if !buf.is_null() && len >= required {
            std::ptr::copy_nonoverlapping(text.as_ptr(), buf.cast(), text.len());
            *buf.add(text.len()) = 0;
        }
        required
    })
}
unsafe extern "system" fn set_bounds(id: GuiId, rect: Rect) -> i32 {
    guard_or(0, || {
        (rect_ok(rect) && widget(id).is_some_and(|w| w.set_bounds(rect))).into()
    })
}
unsafe extern "system" fn enable(id: GuiId, yes: i32) -> i32 {
    guard_or(0, || {
        let Some(w) = widget(id) else { return 0 };
        w.enable(yes != 0);
        1
    })
}
unsafe extern "system" fn show(id: GuiId, yes: i32) -> i32 {
    guard_or(0, || {
        let Some(w) = widget(id) else { return 0 };
        w.show(yes != 0);
        1
    })
}
unsafe extern "system" fn native(id: GuiId) -> usize {
    guard_or(0, || widget(id).map_or(0, |w| w.native()))
}
unsafe extern "system" fn destroy(id: GuiId) -> i32 {
    guard_or(0, || {
        let Some(w) = widget(id) else { return 0 };
        forget(id);
        w.destroy();
        1
    })
}
unsafe extern "system" fn quit() {
    guard_void(|| {
        if session(|s| std::mem::replace(&mut s.stopping, true)) == Some(false) {
            platform::exit();
        }
    });
}
pub static API: Table = Table {
    version: VERSION,
    size: std::mem::size_of::<Table>() as u32,
    backend: platform::BACKEND,
    reserved: 0,
    run,
    create,
    set_text,
    copy_text,
    set_bounds,
    enable,
    show,
    native,
    destroy,
    quit,
};
