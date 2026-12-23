//! Versioned GUI service. Providers own the UI thread, event loop and all native objects.
//! A GuiId is a per-loop token, never an HWND, a pointer or a legacy HUNIT.
use core::ffi::{c_char, c_void};

pub const VERSION: u32 = 1;
pub const WIN32: u32 = 1;
pub const FRAME: u32 = 1;
pub const BUTTON: u32 = 2;
pub const LABEL: u32 = 3;
pub const EDIT: u32 = 4;
pub const READY: u32 = 1;
pub const CLICK: u32 = 2;
pub const CLOSING: u32 = 3;
pub type GuiId = usize;
/// Only CLOSING uses the callback result. Return zero to veto.
pub type Callback = unsafe extern "system" fn(*mut c_void, GuiId, u32) -> i32;

#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Rect {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

#[repr(C)]
pub struct Table {
    pub version: u32,
    pub size: u32,
    pub backend: u32,
    pub reserved: u32,
    /// Enter from the main thread. No callbacks may outlive this call.
    pub run: unsafe extern "system" fn(Option<Callback>, *mut c_void) -> i32,
    /// Text is UTF-8 and borrowed until return. Frames start hidden.
    pub create: unsafe extern "system" fn(u32, GuiId, Rect, *const c_char) -> GuiId,
    pub set_text: unsafe extern "system" fn(GuiId, *const c_char) -> i32,
    /// Returns required bytes including NUL, 0 on error. Never writes a partial string.
    pub copy_text: unsafe extern "system" fn(GuiId, *mut c_char, usize) -> usize,
    pub set_bounds: unsafe extern "system" fn(GuiId, Rect) -> i32,
    pub enable: unsafe extern "system" fn(GuiId, i32) -> i32,
    pub show: unsafe extern "system" fn(GuiId, i32) -> i32,
    /// Borrowed pointer or HWND, usable on the UI thread until destruction.
    pub native: unsafe extern "system" fn(GuiId) -> usize,
    pub destroy: unsafe extern "system" fn(GuiId) -> i32,
    pub quit: unsafe extern "system" fn(),
}

const _: () = assert!(core::mem::size_of::<Table>() == 16 + 10 * core::mem::size_of::<usize>());

/// # Safety
/// A non-sentinel host reply must point to a permanent, readable API header.
/// Version 1 requires all function slots.
pub unsafe fn checked(raw: usize) -> Option<&'static Table> {
    if raw < 4096 || raw == crate::notify_result::ERR || raw % core::mem::align_of::<Table>() != 0 {
        return None;
    }
    let h = raw as *const u32;
    if *h != VERSION || (*h.add(1) as usize) < core::mem::size_of::<Table>() {
        return None;
    }
    Some(&*(raw as *const Table))
}
