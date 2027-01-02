//! EDK fast-path container reflection (`'EDKR'`, 0 parent subclasses).

use core::ptr;
use std::cell::Cell;

use edk::abi::Handle;
use edk::ui::win32::{reflect_msg, EDK_REFLECT_MAGIC, WM_EDK_QUERY_REFLECT};

use super::w32;

struct ReflectFrame {
    target: usize,
    reflected_msg: u32,
    child_handled: bool,
    prev: *mut ReflectFrame,
}

struct ForwardFrame {
    child: usize,
    msg: u32,
    prev: *mut ForwardFrame,
}

thread_local! {
    static CURRENT_REFLECT_FRAME: Cell<*mut ReflectFrame> = const { Cell::new(ptr::null_mut()) };
    static CURRENT_FORWARD_FRAME: Cell<*mut ForwardFrame> = const { Cell::new(ptr::null_mut()) };
}

fn is_forwarding_to_initial_parent(h_child: Handle, msg: u32) -> bool {
    let target = h_child as usize;
    CURRENT_FORWARD_FRAME.with(|cell| {
        let mut cur = cell.get();
        while !cur.is_null() {
            unsafe {
                if (*cur).child == target && (*cur).msg == msg {
                    return true;
                }
                cur = (*cur).prev;
            }
        }
        false
    })
}

/// Marks the currently executing reflected message on `hwnd` as explicitly handled by the child
/// (even if its returned `LRESULT` is `0`).
pub fn mark_reflected_handled(hwnd: Handle, msg: u32) {
    CURRENT_REFLECT_FRAME.with(|cell| {
        let cur = cell.get();
        if !cur.is_null() {
            unsafe {
                if (*cur).target == (hwnd as usize) && (*cur).reflected_msg == msg {
                    (*cur).child_handled = true;
                }
            }
        }
    });
}

unsafe fn resolve_reflect_target(
    h_container: Handle,
    msg: u32,
    _wparam: usize,
    lparam: isize,
) -> Handle {
    match msg {
        w32::WM_COMMAND => {
            if lparam != 0 {
                lparam as Handle
            } else {
                ptr::null_mut()
            }
        }
        w32::WM_NOTIFY => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::NMHDR)).hwnd_from
            }
        }
        w32::WM_CTLCOLORMSGBOX
        | w32::WM_CTLCOLOREDIT
        | w32::WM_CTLCOLORLISTBOX
        | w32::WM_CTLCOLORBTN
        | w32::WM_CTLCOLORDLG
        | w32::WM_CTLCOLORSCROLLBAR
        | w32::WM_CTLCOLORSTATIC => lparam as Handle,
        w32::WM_DRAWITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
                if dis.ctl_type == w32::ODT_MENU {
                    ptr::null_mut()
                } else {
                    dis.hwnd_item
                }
            }
        }
        w32::WM_MEASUREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                let mis = &*(lparam as *const w32::MEASUREITEMSTRUCT);
                if mis.ctl_type == w32::ODT_MENU {
                    ptr::null_mut()
                } else {
                    w32::GetDlgItem(h_container, mis.ctl_id as i32)
                }
            }
        }
        w32::WM_COMPAREITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::COMPAREITEMSTRUCT)).hwnd_item
            }
        }
        w32::WM_DELETEITEM => {
            if lparam == 0 {
                ptr::null_mut()
            } else {
                (*(lparam as *const w32::DELETEITEMSTRUCT)).hwnd_item
            }
        }
        w32::WM_HSCROLL | w32::WM_VSCROLL => {
            if lparam != 0 {
                lparam as Handle
            } else {
                ptr::null_mut()
            }
        }
        _ => ptr::null_mut(),
    }
}

/// Fast-Path container reflection handler for `窗口` (and any future container control).
/// Answers `WM_EDK_QUERY_REFLECT` with `'EDKR'` (`EDK_REFLECT_MAGIC`) and reflects
/// `WM_COMMAND`, `WM_NOTIFY`, `WM_CTLCOLOR*`, `WM_DRAWITEM`, `WM_MEASUREITEM`, `WM_H/VSCROLL`
/// directly to the child control as `WM_EDK_REFLECT_BASE + msg`.
pub unsafe fn handle_container_reflect(
    h_container: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if msg == WM_EDK_QUERY_REFLECT {
        return Some(EDK_REFLECT_MAGIC);
    }
    let h_child = resolve_reflect_target(h_container, msg, wparam, lparam);
    if h_child.is_null() || h_child == h_container || w32::IsWindow(h_child) == 0 {
        return None;
    }
    if is_forwarding_to_initial_parent(h_child, msg) {
        return None;
    }
    let rmsg = reflect_msg(msg);
    let mut frame = ReflectFrame {
        target: h_child as usize,
        reflected_msg: rmsg,
        child_handled: false,
        prev: ptr::null_mut(),
    };
    CURRENT_REFLECT_FRAME.with(|cell| {
        frame.prev = cell.get();
        cell.set(&mut frame as *mut ReflectFrame);
    });
    let lr = w32::SendMessageW(h_child, rmsg, wparam, lparam);
    CURRENT_REFLECT_FRAME.with(|cell| {
        cell.set(frame.prev);
    });
    let is_ctlcolor = msg >= w32::WM_CTLCOLORMSGBOX && msg <= w32::WM_CTLCOLORSTATIC;
    if is_ctlcolor {
        if lr != 0 {
            Some(lr)
        } else {
            None
        }
    } else if frame.child_handled || lr != 0 {
        Some(lr)
    } else {
        // Unified runtime SetParent fallback: if a child control (e.g. a classic Win32 or
        // third-party FNE that subclassed its creation parent without `rebind_parent`) was
        // reparented into this container after creation, forward unhandled child notifications
        // back to its recorded `initial_parent` so parent-subclass handlers still fire.
        let orig_parent = crate::runtime::ui_host::initial_parent_of_hwnd(h_child);
        if !orig_parent.is_null()
            && orig_parent != h_container
            && w32::IsWindow(orig_parent) != 0
        {
            struct ForwardGuard(*mut ForwardFrame);
            impl Drop for ForwardGuard {
                fn drop(&mut self) {
                    CURRENT_FORWARD_FRAME.with(|cell| cell.set(self.0));
                }
            }
            let mut fframe = ForwardFrame {
                child: h_child as usize,
                msg,
                prev: ptr::null_mut(),
            };
            let _guard = CURRENT_FORWARD_FRAME.with(|cell| {
                fframe.prev = cell.get();
                cell.set(&mut fframe as *mut ForwardFrame);
                ForwardGuard(fframe.prev)
            });
            let flr = w32::SendMessageW(orig_parent, msg, wparam, lparam);
            if flr != 0 {
                return Some(flr);
            }
        }
        None
    }
}
