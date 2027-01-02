use core::ptr;

use edk::abi::{HUnit, Handle, NotifyLib, NotifyParam, NotifyRet};
use edk::ui::WindowHandleBase;

#[cfg(windows)]
use crate::runtime::ui_common;
use crate::runtime::ui_common::kind_tag;
use super::*;

// 3. NotifyLib 1007..1011 (+ 1015) Core Window Wrapper Protocol

/// 1007 (`NAS_CREATE_CWND_OBJECT_FROM_HWND`): allocates an opaque `HUNIT` for an alive,
/// unwrapped `HWND` AND automatically installs `CORE_COMMON_SUBCLASS_ID` so ANY foreign
/// `HWND` gains all 12 common events (`-1..-12`) and automatic `WM_NCDESTROY` cleanup!
///
/// Rejects null, dead, or duplicate `HWND`s (returning `0`).
pub fn create_from_hwnd(hwnd: Handle) -> HUnit {
    create_from_hwnd_with_meta(hwnd, None)
}

pub fn create_from_hwnd_with_meta(hwnd: Handle, meta: Option<ForeignUnitMeta>) -> HUnit {
    if !is_window_alive(hwnd) {
        return 0;
    }
    let raw = hwnd as usize;
    let wrapper_ptr = Box::into_raw(Box::new(WindowHandleBase::new(
        raw,
        ptr::null_mut(),
        kind_tag::FOREIGN,
    )));
    let hunit = wrapper_ptr as HUnit;
    let (form_id, unit_id, in_design_mode) = match meta {
        Some(m) => (m.form_id, m.unit_id, m.in_design_mode != 0),
        None => (0, 0, false),
    };

    {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if g.by_hwnd.contains_key(&raw) {
            drop(g);
            unsafe {
                drop(Box::from_raw(wrapper_ptr));
            }
            return 0;
        }
        g.live.insert(
            hunit,
            CoreUnitRecord {
                wrapper: OwnedWrapper(wrapper_ptr),
                hwnd: raw,
                form_id,
                unit_id,
                in_design_mode,
                kind_tag: kind_tag::FOREIGN,
                is_container: false,
                initial_parent: capture_initial_parent(hwnd),
                state_ptr: 0,
                msg_handler: None,
                wants_dialog_key: None,
                on_nc_destroy: None,
                drop_fn: None,
                #[cfg(windows)]
                reflect_guard: None,
                subclass_installed: false,
            },
        );
        g.by_hwnd.insert(raw, hunit);
        insert_id_links(&mut g, hunit, form_id, unit_id, kind_tag::FOREIGN);
    }

    #[cfg(windows)]
    {
        let ok = install_core_subclass(hwnd, hunit);
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(rec) = g.live.get_mut(&hunit) {
            rec.subclass_installed = ok;
        }
    }

    hunit
}

/// 1008 (`NAS_DELETE_CWND_OBJECT`): removes subclass and frees wrapper/state; if still
/// attached and `flags == 0`, destroys `HWND` outside the lock (preventing `WM_NCDESTROY` deadlock).
pub fn delete_cwnd_object(hunit: HUnit, flags: NotifyParam) -> bool {
    if hunit == 0 {
        return false;
    }

    if flags == 0 {
        let hwnd_to_destroy = {
            let g = registry().lock().unwrap_or_else(|e| e.into_inner());
            let Some(rec) = g.live.get(&hunit) else {
                return false;
            };
            rec.hwnd as Handle
        };
        if !hwnd_to_destroy.is_null() && is_window_alive(hwnd_to_destroy) {
            destroy_window_if_alive(hwnd_to_destroy);
            // If WM_NCDESTROY already cleaned up `hunit`, we're done!
            let remaining = {
                let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
                let rec_opt = g.live.remove(&hunit);
                if let Some(ref rec) = rec_opt {
                    if rec.hwnd != 0 && g.by_hwnd.get(&rec.hwnd).copied() == Some(hunit) {
                        g.by_hwnd.remove(&rec.hwnd);
                    }
                    remove_id_links(&mut g, hunit, rec.form_id, rec.unit_id);
                }
                rec_opt
            };
            if let Some(rec) = remaining {
                unsafe { drop_record_resources(rec, ptr::null_mut(), false) };
            }
            return true;
        }
    }

    // flags != 0 (free wrapper only, keep HWND alive) OR HWND was already detached/dead:
    let rec = {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        let Some(rec) = g.live.remove(&hunit) else {
            return false;
        };
        if rec.hwnd != 0 && g.by_hwnd.get(&rec.hwnd).copied() == Some(hunit) {
            g.by_hwnd.remove(&rec.hwnd);
        }
        remove_id_links(&mut g, hunit, rec.form_id, rec.unit_id);
        rec
    };

    #[cfg(windows)]
    if rec.subclass_installed && rec.hwnd != 0 {
        remove_core_subclass(rec.hwnd as Handle);
    }

    unsafe { drop_record_resources(rec, ptr::null_mut(), false) };
    true
}

/// 1009 (`NAS_DETACH_CWND_OBJECT`): cleanly removes our common-event subclass and detaches
/// the `HWND` without destroying either the `HWND` or the `HUNIT` wrapper.
pub fn detach_cwnd_object(hunit: HUnit) -> Handle {
    if hunit == 0 {
        return ptr::null_mut();
    }
    let (raw, was_subclassed) = {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        let Some(rec) = g.live.get_mut(&hunit) else {
            return ptr::null_mut();
        };
        let raw = rec.hwnd;
        if raw == 0 {
            return ptr::null_mut();
        }
        let sub = rec.subclass_installed;
        rec.hwnd = 0;
        rec.subclass_installed = false;
        unsafe {
            (*rec.wrapper.0).set_hwnd(0);
        }
        if g.by_hwnd.get(&raw).copied() == Some(hunit) {
            g.by_hwnd.remove(&raw);
        }
        (raw, sub)
    };

    #[cfg(windows)]
    if was_subclassed {
        remove_core_subclass(raw as Handle);
    }
    #[cfg(not(windows))]
    let _ = was_subclassed;

    raw as Handle
}

/// 1010 (`NAS_GET_HWND_OF_CWND_OBJECT`): returns attached live `HWND`, or null for
/// null / detached / deleted / destroyed wrappers (zero UAF).
pub fn get_hwnd_of_cwnd_object(hunit: HUnit) -> Handle {
    if hunit == 0 {
        return ptr::null_mut();
    }
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    let Some(rec) = g.live.get_mut(&hunit) else {
        return ptr::null_mut();
    };
    let raw = rec.hwnd;
    if raw == 0 {
        return ptr::null_mut();
    }
    let hwnd = raw as Handle;
    if !is_window_alive(hwnd) {
        rec.hwnd = 0;
        rec.subclass_installed = false;
        unsafe {
            (*rec.wrapper.0).set_hwnd(0);
        }
        if g.by_hwnd.get(&raw).copied() == Some(hunit) {
            g.by_hwnd.remove(&raw);
        }
        return ptr::null_mut();
    }
    hwnd
}

/// 1011 (`NAS_ATTACH_CWND_OBJECT`): re-binds an alive, unwrapped `hwnd` (`dwParam1`)
/// to a live, currently detached `hunit` (`dwParam2`) and re-installs `CORE_COMMON_SUBCLASS_ID`.
pub fn attach_cwnd_object(hwnd: Handle, hunit: HUnit) -> bool {
    if hunit == 0 || !is_window_alive(hwnd) {
        return false;
    }
    let raw = hwnd as usize;
    {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if g.by_hwnd.contains_key(&raw) {
            return false;
        }
        let Some(rec) = g.live.get_mut(&hunit) else {
            return false;
        };
        if rec.hwnd != 0 {
            return false;
        }
        rec.hwnd = raw;
        if rec.initial_parent == 0 {
            rec.initial_parent = capture_initial_parent(hwnd);
        }
        unsafe {
            (*rec.wrapper.0).set_hwnd(raw);
        }
        g.by_hwnd.insert(raw, hunit);
    }

    #[cfg(windows)]
    {
        let ok = install_core_subclass(hwnd, hunit);
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(rec) = g.live.get_mut(&hunit) {
            rec.subclass_installed = ok;
        }
    }

    true
}

/// Dispatches `NotifyLib` 1007..1011 (+ 1015 `NAS_BIND_UNIT_META`). Returns `Some(ret)` if handled.
pub fn try_dispatch_notify_lib(
    msg: NotifyLib,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    if msg.raw() == NAS_BIND_UNIT_META {
        let hunit = p1 as HUnit;
        if hunit == 0 || p2 == 0 {
            return Some(0);
        }
        let meta = unsafe { ptr::read_unaligned(p2 as *const ForeignUnitMeta) };
        return Some(usize::from(bind_foreign_unit_id(
            hunit,
            meta.form_id,
            meta.unit_id,
            meta.in_design_mode != 0,
        )));
    }
    match msg {
        NotifyLib::NAS_CREATE_CWND_OBJECT_FROM_HWND => {
            let meta = if p2 != 0 {
                Some(unsafe { ptr::read_unaligned(p2 as *const ForeignUnitMeta) })
            } else {
                None
            };
            Some(create_from_hwnd_with_meta(p1 as Handle, meta) as NotifyRet)
        }
        NotifyLib::NAS_DELETE_CWND_OBJECT => {
            Some(usize::from(delete_cwnd_object(p1 as HUnit, p2)))
        }
        NotifyLib::NAS_DETACH_CWND_OBJECT => {
            Some(detach_cwnd_object(p1 as HUnit) as NotifyRet)
        }
        NotifyLib::NAS_GET_HWND_OF_CWND_OBJECT => {
            Some(get_hwnd_of_cwnd_object(p1 as HUnit) as NotifyRet)
        }
        NotifyLib::NAS_ATTACH_CWND_OBJECT => {
            // Exact Easy Language wire order: p1 = HWND, p2 = HUNIT!
            Some(usize::from(attach_cwnd_object(p1 as Handle, p2 as HUnit)))
        }
        _ => None,
    }
}

/// Clears all tracked entries on `FREE_LIB_DATA` (removes subclasses, frees wrappers/states,
/// without destroying external windows).
pub fn shutdown() {
    let records: Vec<CoreUnitRecord> = {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        g.by_hwnd.clear();
        g.by_id.clear();
        g.forms_by_id.clear();
        g.live.drain().map(|(_, v)| v).collect()
    };
    for rec in records {
        #[cfg(windows)]
        if rec.subclass_installed && rec.hwnd != 0 {
            remove_core_subclass(rec.hwnd as Handle);
        }
        unsafe { drop_record_resources(rec, ptr::null_mut(), false) };
    }
    #[cfg(windows)]
    ui_common::destroy_hide_owner_window();
}

