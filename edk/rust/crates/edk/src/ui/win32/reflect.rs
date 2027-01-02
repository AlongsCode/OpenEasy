//! Adaptive parent message reflection (`WM_EDK_QUERY_REFLECT` / `WM_EDK_REFLECT_BASE`).
//! Matches `edk/include/edk/os/win32/subclass.hpp`.

use core::ptr;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use super::ffi::*;

/// Query message sent to a parent window to probe native EDK reflection support.
pub const WM_EDK_QUERY_REFLECT: UINT = 0xBB00;
/// Magic return value `'EDKR'` (`0x45444B52`) answering `WM_EDK_QUERY_REFLECT`
/// (exact match to `edk::os::win32::EDK_REFLECT_MAGIC` in `subclass.hpp:60`).
pub const EDK_REFLECT_MAGIC: LRESULT = 0x4544_4B52;
/// Base message ID for reflected notifications (`WM_EDK_REFLECT_BASE + orig_msg`).
pub const WM_EDK_REFLECT_BASE: UINT = 0xBC00;

#[inline]
pub const fn reflect_msg(msg: UINT) -> UINT {
    WM_EDK_REFLECT_BASE + msg
}

#[inline]
pub const fn is_reflected_msg(msg: UINT) -> bool {
    msg >= WM_EDK_REFLECT_BASE && msg < (WM_EDK_REFLECT_BASE + 0x0400)
}

#[inline]
pub const fn unreflect_msg(msg: UINT) -> UINT {
    msg - WM_EDK_REFLECT_BASE
}

// Distinct from C++ subclass.hpp's 'EDKP' (0x45444B50) so Rust and C++ fallback
// reflectors can safely coexist on the same legacy parent window without collision.
const RUST_PARENT_REFLECTOR_ID: UINT_PTR = 0x4544_5250; // 'EDRP'

static PARENT_REFLECTORS: OnceLock<Mutex<HashMap<usize, usize>>> = OnceLock::new();

fn parent_reflector_map() -> &'static Mutex<HashMap<usize, usize>> {
    PARENT_REFLECTORS.get_or_init(|| Mutex::new(HashMap::new()))
}

#[inline]
const fn is_ctlcolor_msg(msg: UINT) -> bool {
    msg >= WM_CTLCOLORMSGBOX && msg <= WM_CTLCOLORSTATIC
}

unsafe fn resolve_reflect_target(
    h_container: HWND,
    msg: UINT,
    _wparam: WPARAM,
    lparam: LPARAM,
) -> HWND {
    match msg {
        WM_COMMAND => {
            if lparam != 0 {
                lparam as HWND
            } else {
                ptr::null_mut()
            }
        }
        WM_NOTIFY => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const NMHDR)).hwnd_from
            }
        }
        WM_CTLCOLORMSGBOX
        | WM_CTLCOLOREDIT
        | WM_CTLCOLORLISTBOX
        | WM_CTLCOLORBTN
        | WM_CTLCOLORDLG
        | WM_CTLCOLORSCROLLBAR
        | WM_CTLCOLORSTATIC => lparam as HWND,
        WM_DRAWITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let dis = &*(lparam as *const DRAWITEMSTRUCT);
                if dis.ctl_type == ODT_MENU {
                    ptr::null_mut()
                } else {
                    dis.hwnd_item
                }
            }
        }
        WM_MEASUREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let mis = &*(lparam as *const MEASUREITEMSTRUCT);
                if mis.ctl_type == ODT_MENU {
                    ptr::null_mut()
                } else {
                    GetDlgItem(h_container, mis.ctl_id as i32)
                }
            }
        }
        WM_COMPAREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const COMPAREITEMSTRUCT)).hwnd_item
            }
        }
        WM_DELETEITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const DELETEITEMSTRUCT)).hwnd_item
            }
        }
        WM_HSCROLL | WM_VSCROLL => {
            if lparam != 0 {
                lparam as HWND
            } else {
                ptr::null_mut()
            }
        }
        _ => ptr::null_mut(),
    }
}

unsafe extern "system" fn parent_reflector_proc(
    h_parent: HWND,
    msg: UINT,
    wparam: WPARAM,
    lparam: LPARAM,
    u_id_subclass: UINT_PTR,
    _dw_ref_data: DWORD_PTR,
) -> LRESULT {
    if msg == WM_NCDESTROY {
        if let Ok(mut map) = parent_reflector_map().lock() {
            map.remove(&(h_parent as usize));
        }
        RemoveWindowSubclass(h_parent, parent_reflector_proc, u_id_subclass);
        return DefSubclassProc(h_parent, msg, wparam, lparam);
    }

    // Do NOT answer WM_EDK_QUERY_REFLECT on fallback-subclassed parents so
    // sibling controls still increment the refcount.
    let h_child = resolve_reflect_target(h_parent, msg, wparam, lparam);
    if !h_child.is_null() && h_child != h_parent && IsWindow(h_child) != 0 {
        let lr = SendMessageW(h_child, reflect_msg(msg), wparam, lparam);
        if is_ctlcolor_msg(msg) {
            if lr != 0 {
                return lr;
            }
        } else if lr != 0 {
            return lr;
        }
    }

    DefSubclassProc(h_parent, msg, wparam, lparam)
}

/// Probes whether `h_parent` natively implements EDK container reflection (`Fast Path`).
pub unsafe fn parent_supports_edk_reflect(h_parent: HWND) -> bool {
    if h_parent.is_null() || IsWindow(h_parent) == 0 {
        return false;
    }
    SendMessageW(h_parent, WM_EDK_QUERY_REFLECT, 0, 0) == EDK_REFLECT_MAGIC
}

/// Acquires a ref-counted fallback reflector on `h_parent` only when `h_parent`
/// does not natively answer `WM_EDK_QUERY_REFLECT == EDK_REFLECT_MAGIC`.
/// Returns `true` iff a fallback reference was acquired (no parent subclass on Fast Path).
pub unsafe fn acquire_parent_reflector(h_parent: HWND) -> bool {
    if h_parent.is_null() || IsWindow(h_parent) == 0 {
        return false;
    }
    if parent_supports_edk_reflect(h_parent) {
        return false; // Fast Path: container handles reflection directly.
    }

    let key = h_parent as usize;
    let mut map = parent_reflector_map()
        .lock()
        .unwrap_or_else(|e| e.into_inner());
    if let Some(cnt) = map.get_mut(&key) {
        *cnt += 1;
        return true;
    }
    if SetWindowSubclass(h_parent, parent_reflector_proc, RUST_PARENT_REFLECTOR_ID, 0) == 0 {
        return false;
    }
    map.insert(key, 1);
    true
}

/// Releases one fallback reflector reference on `h_parent`; removes subclass when count hits 0.
pub unsafe fn release_parent_reflector(h_parent: HWND) {
    if h_parent.is_null() {
        return;
    }
    let key = h_parent as usize;
    let should_remove = {
        let mut map = parent_reflector_map()
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        match map.get_mut(&key) {
            Some(cnt) if *cnt <= 1 => {
                map.remove(&key);
                true
            }
            Some(cnt) => {
                *cnt -= 1;
                false
            }
            None => false,
        }
    };
    if should_remove && IsWindow(h_parent) != 0 {
        RemoveWindowSubclass(h_parent, parent_reflector_proc, RUST_PARENT_REFLECTOR_ID);
    }
}

/// Diagnostic helper: number of parent HWNDs currently carrying a Rust fallback reflector.
pub fn active_parent_reflector_count() -> usize {
    parent_reflector_map()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .len()
}

/// Diagnostic helper: fallback reflector refcount on a specific `h_parent`.
pub fn parent_reflector_refcount(h_parent: HWND) -> usize {
    if h_parent.is_null() {
        return 0;
    }
    parent_reflector_map()
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .get(&(h_parent as usize))
        .copied()
        .unwrap_or(0)
}

/// RAII guard tracking adaptive parent reflection (Fast Path or Fallback Path) for a child HWND.
/// Call `check_parent_change()` on `WM_SHOWWINDOW` to handle `SetParent` reparenting cleanly.
pub struct ChildReflectionGuard {
    child: HWND,
    initial_parent: HWND,
    current_parent: HWND,
    initial_reflected: bool,
    current_reflected: bool,
}

impl ChildReflectionGuard {
    /// Attaches adaptive reflection for `child_hwnd` (probing `initial_parent` and `GetParent`).
    pub unsafe fn attach(child_hwnd: HWND, explicit_initial_parent: HWND) -> Self {
        let actual_parent = if !child_hwnd.is_null() && IsWindow(child_hwnd) != 0 {
            GetParent(child_hwnd)
        } else {
            ptr::null_mut()
        };
        let initial_parent = if !explicit_initial_parent.is_null() {
            explicit_initial_parent
        } else {
            actual_parent
        };
        let initial_reflected = if !initial_parent.is_null() {
            acquire_parent_reflector(initial_parent)
        } else {
            false
        };
        let current_reflected =
            if !actual_parent.is_null() && actual_parent != initial_parent {
                acquire_parent_reflector(actual_parent)
            } else {
                false
            };
        Self {
            child: child_hwnd,
            initial_parent,
            current_parent: actual_parent,
            initial_reflected,
            current_reflected,
        }
    }

    /// Detects `SetParent` reparenting (typically called on `WM_SHOWWINDOW`).
    pub unsafe fn check_parent_change(&mut self) {
        if self.child.is_null() || IsWindow(self.child) == 0 {
            return;
        }
        let now_parent = GetParent(self.child);
        if now_parent == self.current_parent {
            return;
        }
        if self.current_reflected
            && !self.current_parent.is_null()
            && self.current_parent != self.initial_parent
        {
            release_parent_reflector(self.current_parent);
            self.current_reflected = false;
        }
        self.current_parent = now_parent;
        if !self.current_parent.is_null() && self.current_parent != self.initial_parent {
            self.current_reflected = acquire_parent_reflector(self.current_parent);
        }
    }

    /// Returns `true` iff a Fallback Path parent reflector was attached to the initial parent.
    #[inline]
    pub fn uses_fallback_reflector(&self) -> bool {
        self.initial_reflected || self.current_reflected
    }

    /// Detaches any fallback parent reflector references immediately.
    pub unsafe fn detach(&mut self) {
        if self.current_reflected
            && !self.current_parent.is_null()
            && self.current_parent != self.initial_parent
        {
            release_parent_reflector(self.current_parent);
        }
        self.current_reflected = false;

        if self.initial_reflected && !self.initial_parent.is_null() {
            release_parent_reflector(self.initial_parent);
        }
        self.initial_reflected = false;
        self.child = ptr::null_mut();
        self.initial_parent = ptr::null_mut();
        self.current_parent = ptr::null_mut();
    }
}

impl Drop for ChildReflectionGuard {
    fn drop(&mut self) {
        unsafe {
            self.detach();
        }
    }
}

/// Convenience helper attaching adaptive reflection for `child_hwnd`.
pub unsafe fn attach_child_reflection(
    child_hwnd: HWND,
    initial_parent: HWND,
) -> ChildReflectionGuard {
    ChildReflectionGuard::attach(child_hwnd, initial_parent)
}
