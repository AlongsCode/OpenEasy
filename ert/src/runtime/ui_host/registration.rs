use core::ffi::c_void;
use core::ptr;

use edk::abi::{notify_result, HUnit, Handle, MDataInf, NotifySys, SDT_INT, SDT_INT_PTR, SDT_NULL, SDT_PTR};
use edk::ui::WindowHandleBase;
#[cfg(windows)]
use edk::ui::win32::ChildReflectionGuard;

use crate::runtime::ui_common::kind_tag;
use crate::runtime::value;
use super::*;

// 2. Native Unit Registration & Typed State Accessors

unsafe fn drop_boxed_state<T>(ptr_raw: *mut c_void) {
    if !ptr_raw.is_null() {
        drop(Box::from_raw(ptr_raw as *mut T));
    }
}

/// Registers a newly created native `ert` Win32 component (`窗口`, `编辑框`, `标签`, `按钮`, ...):
/// - Allocates an opaque `HUNIT` (`WindowHandleBase`),
/// - Automatically installs `CORE_COMMON_SUBCLASS_ID` (12 common events + dialog keys + `WM_NCDESTROY`),
/// - Attaches adaptive `ChildReflectionGuard` when `kind_tag != WIN_FORM && !parent_for_reflect.is_null()`,
/// - Indexes `hunit`, `hwnd`, `(form_id, unit_id)`, and `forms_by_id`.
#[allow(clippy::too_many_arguments)]
pub fn register_native_unit<T>(
    hwnd: Handle,
    parent_for_reflect: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    tag: u32,
    state: Box<T>,
    msg_handler: Option<UnitMsgHandler>,
    wants_dialog_key: Option<UnitWantsKeyFn>,
    on_nc_destroy: Option<UnitNcDestroyFn>,
) -> HUnit {
    if !is_window_alive(hwnd) {
        return 0;
    }
    let raw_hwnd = hwnd as usize;
    let state_raw = Box::into_raw(state) as *mut c_void;
    let wrapper_ptr = Box::into_raw(Box::new(WindowHandleBase::new(raw_hwnd, state_raw, tag)));
    let hunit = wrapper_ptr as HUnit;

    #[cfg(windows)]
    let reflect_guard = if tag != kind_tag::WIN_FORM && !parent_for_reflect.is_null() {
        Some(SendReflectGuard(unsafe {
            ChildReflectionGuard::attach(hwnd, parent_for_reflect)
        }))
    } else {
        None
    };
    #[cfg(not(windows))]
    let _ = parent_for_reflect;

    {
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if g.by_hwnd.contains_key(&raw_hwnd) {
            drop(g);
            #[cfg(windows)]
            drop(reflect_guard);
            unsafe {
                drop(Box::from_raw(state_raw as *mut T));
                drop(Box::from_raw(wrapper_ptr));
            }
            return 0;
        }
        g.live.insert(
            hunit,
            CoreUnitRecord {
                wrapper: OwnedWrapper(wrapper_ptr),
                hwnd: raw_hwnd,
                form_id,
                unit_id,
                in_design_mode,
                kind_tag: tag,
                is_container: default_is_container(tag),
                initial_parent: capture_initial_parent(hwnd),
                state_ptr: state_raw as usize,
                msg_handler,
                wants_dialog_key,
                on_nc_destroy,
                drop_fn: Some(drop_boxed_state::<T>),
                #[cfg(windows)]
                reflect_guard,
                subclass_installed: false,
            },
        );
        g.by_hwnd.insert(raw_hwnd, hunit);
        insert_id_links(&mut g, hunit, form_id, unit_id, tag);
    }

    #[cfg(windows)]
    {
        if !install_core_subclass(hwnd, hunit) {
            let rec = {
                let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
                g.by_hwnd.remove(&raw_hwnd);
                remove_id_links(&mut g, hunit, form_id, unit_id);
                g.live.remove(&hunit)
            };
            if let Some(r) = rec {
                unsafe { drop_record_resources(r, ptr::null_mut(), false) };
            }
            return 0;
        }
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(rec) = g.live.get_mut(&hunit) {
            rec.subclass_installed = true;
        }
    }

    hunit
}

/// Binds or updates metadata & callbacks on an existing live `HUNIT` (native or foreign `1007`).
#[allow(clippy::too_many_arguments)]
pub fn bind_unit_meta(
    hunit: HUnit,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    tag: u32,
    state_ptr: *mut c_void,
    msg_handler: Option<UnitMsgHandler>,
    wants_dialog_key: Option<UnitWantsKeyFn>,
    on_nc_destroy: Option<UnitNcDestroyFn>,
    drop_fn: Option<UnitDropFn>,
) -> bool {
    if hunit == 0 {
        return false;
    }
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    let old_ids = match g.live.get(&hunit) {
        Some(rec) => (rec.form_id, rec.unit_id),
        None => return false,
    };
    remove_id_links(&mut g, hunit, old_ids.0, old_ids.1);
    if let Some(rec) = g.live.get_mut(&hunit) {
        rec.form_id = form_id;
        rec.unit_id = unit_id;
        rec.in_design_mode = in_design_mode;
        if tag != kind_tag::NONE {
            rec.kind_tag = tag;
            unsafe {
                (*rec.wrapper.0).kind_tag = tag;
            }
        }
        if !state_ptr.is_null() {
            rec.state_ptr = state_ptr as usize;
            unsafe {
                (*rec.wrapper.0).user_data = state_ptr;
            }
        }
        if msg_handler.is_some() {
            rec.msg_handler = msg_handler;
        }
        if wants_dialog_key.is_some() {
            rec.wants_dialog_key = wants_dialog_key;
        }
        if on_nc_destroy.is_some() {
            rec.on_nc_destroy = on_nc_destroy;
        }
        if drop_fn.is_some() {
            rec.drop_fn = drop_fn;
        }
        let final_tag = rec.kind_tag;
        insert_id_links(&mut g, hunit, form_id, unit_id, final_tag);
        true
    } else {
        false
    }
}

/// Binds `(form_id, unit_id, in_design_mode)` onto a foreign `1007` `HUNIT` so all 12 common
/// events (`-1..-12`) and shared window methods resolve it automatically.
pub fn bind_foreign_unit_id(
    hunit: HUnit,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
) -> bool {
    bind_unit_meta(
        hunit,
        form_id,
        unit_id,
        in_design_mode,
        kind_tag::NONE,
        ptr::null_mut(),
        None,
        None,
        None,
        None,
    )
}

/// Marks whether a live `HUNIT` acts as a container (`DataTypeState::CONTAINER` / `0x80`),
/// enabling unified container message reflection and `SetParent` notification forwarding.
pub fn set_unit_is_container(hunit: HUnit, is_container: bool) {
    if hunit == 0 {
        return;
    }
    let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
    if let Some(rec) = g.live.get_mut(&hunit) {
        rec.is_container = is_container;
    }
}

/// Returns the initial parent `HWND` recorded when `hwnd` was registered in `ui_host`.
pub fn initial_parent_of_hwnd(hwnd: Handle) -> Handle {
    if hwnd.is_null() {
        return ptr::null_mut();
    }
    let g = registry().lock().unwrap_or_else(|e| e.into_inner());
    let Some(&hunit) = g.by_hwnd.get(&(hwnd as usize)) else {
        return ptr::null_mut();
    };
    g.live
        .get(&hunit)
        .map(|rec| rec.initial_parent as Handle)
        .unwrap_or(ptr::null_mut())
}

/// Updates adaptive reflection guards after `SetParent` reparenting (`WM_SHOWWINDOW` / `置父窗口`).
pub fn check_parent_change_for_hwnd(hwnd: Handle) {
    #[cfg(windows)]
    {
        if hwnd.is_null() {
            return;
        }
        let mut guard_opt = {
            let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
            let Some(&hunit) = g.by_hwnd.get(&(hwnd as usize)) else {
                return;
            };
            let Some(rec) = g.live.get_mut(&hunit) else {
                return;
            };
            rec.reflect_guard.take()
        };
        if let Some(ref mut rg) = guard_opt {
            unsafe {
                rg.0.check_parent_change();
            }
        }
        let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(&hunit) = g.by_hwnd.get(&(hwnd as usize)) {
            if let Some(rec) = g.live.get_mut(&hunit) {
                rec.reflect_guard = guard_opt;
                return;
            }
        }
        drop(g);
        drop(guard_opt);
    }
    #[cfg(not(windows))]
    {
        let _ = hwnd;
    }
}

/// Type-checked state pointer lookup (returns null if `hunit` is dead or `kind_tag` mismatches).
pub fn find_unit_state_ptr(hunit: HUnit, expected_tag: u32) -> *mut c_void {
    if hunit == 0 {
        return ptr::null_mut();
    }
    let g = registry().lock().unwrap_or_else(|e| e.into_inner());
    match g.live.get(&hunit) {
        Some(rec) if rec.kind_tag == expected_tag => rec.state_ptr as *mut c_void,
        _ => ptr::null_mut(),
    }
}

/// Invokes `f(&mut T)` for a live unit matching `expected_tag` (mutex released before calling `f`).
pub unsafe fn with_unit_state<T, R>(
    hunit: HUnit,
    expected_tag: u32,
    f: impl FnOnce(&mut T) -> R,
) -> Option<R> {
    let p = find_unit_state_ptr(hunit, expected_tag);
    if p.is_null() {
        None
    } else {
        Some(f(&mut *(p as *mut T)))
    }
}

/// Resolves `(form_id, unit_id)` and invokes `f(&mut T)` if it matches `expected_tag`.
pub unsafe fn with_unit_state_by_id<T, R>(
    form_id: u32,
    unit_id: u32,
    expected_tag: u32,
    f: impl FnOnce(&mut T) -> R,
) -> Option<R> {
    let hunit = resolve_unit_handle(form_id, unit_id, true);
    with_unit_state(hunit, expected_tag, f)
}

/// Resolves `args[index]` (`UnitRef`) and invokes `f(&mut T)` if it matches `expected_tag`.
pub unsafe fn with_unit_state_by_arg<T, R>(
    args: &[MDataInf],
    index: usize,
    expected_tag: u32,
    f: impl FnOnce(&mut T) -> R,
) -> Option<R> {
    let slot = value::arg_at(args, index)?;
    let unit = slot.value.unit;
    with_unit_state_by_id(unit.form_id, unit.unit_id, expected_tag, f)
}

pub fn find_hunit_by_hwnd(hwnd: Handle) -> HUnit {
    if hwnd.is_null() {
        return 0;
    }
    let g = registry().lock().unwrap_or_else(|e| e.into_inner());
    g.by_hwnd.get(&(hwnd as usize)).copied().unwrap_or(0)
}

pub fn find_kind_tag(hunit: HUnit) -> u32 {
    if hunit == 0 {
        return kind_tag::NONE;
    }
    let g = registry().lock().unwrap_or_else(|e| e.into_inner());
    g.live
        .get(&hunit)
        .map(|r| r.kind_tag)
        .unwrap_or(kind_tag::NONE)
}

/// Resolves `(form_id, unit_id)` to its live `HUNIT`:
/// tries host `NRS_GET_AND_CHECK_UNIT_PTR` / `NRS_GET_UNIT_PTR` first, then falls back
/// to the local `(form_id, unit_id)` and `forms_by_id` maps.
pub fn resolve_unit_handle(form_id: u32, unit_id: u32, check_valid: bool) -> HUnit {
    if form_id == 0 && unit_id == 0 {
        return 0;
    }
    let first_msg = if check_valid {
        NotifySys::NRS_GET_AND_CHECK_UNIT_PTR
    } else {
        NotifySys::NRS_GET_UNIT_PTR
    };
    let h1 = edk::host::notify(first_msg, form_id as usize, unit_id as usize);
    if h1 != 0 && h1 != notify_result::ERR {
        return h1;
    }
    if check_valid {
        let h2 = edk::host::notify(NotifySys::NRS_GET_UNIT_PTR, form_id as usize, unit_id as usize);
        if h2 != 0 && h2 != notify_result::ERR {
            return h2;
        }
    }
    let g = registry().lock().unwrap_or_else(|e| e.into_inner());
    if unit_id != 0 {
        if let Some(&h) = g.by_id.get(&(form_id, unit_id)) {
            return h;
        }
    }
    if unit_id == 0 || (unit_id & 0xFFFF) == 0 {
        if let Some(&h) = g.forms_by_id.get(&form_id) {
            return h;
        }
    }
    g.by_id.get(&(form_id, unit_id)).copied().unwrap_or(0)
}

/// Resolves `(form_id, unit_id)` to its live Win32 `HWND`.
pub fn resolve_unit_hwnd(form_id: u32, unit_id: u32, check_valid: bool) -> Handle {
    let hunit = resolve_unit_handle(form_id, unit_id, check_valid);
    if hunit == 0 {
        return ptr::null_mut();
    }
    let local = get_hwnd_of_cwnd_object(hunit);
    if !local.is_null() {
        return local;
    }
    let raw = edk::host::notify(NotifySys::NAS_GET_HWND_OF_CWND_OBJECT, hunit, 0);
    if raw != 0 && raw != notify_result::ERR {
        let h = raw as Handle;
        if is_window_alive(h) {
            return h;
        }
    }
    ptr::null_mut()
}

/// Resolves `args[index]` (either `UnitRef` or numeric raw `HWND`) to a live Win32 `HWND`.
pub fn resolve_arg_hwnd(args: &[MDataInf], index: usize, check_valid: bool) -> Handle {
    let Some(slot) = value::arg_at(args, index) else {
        return ptr::null_mut();
    };
    if slot.dt_data_type == SDT_NULL {
        return ptr::null_mut();
    }
    let val = slot.value;
    if slot.dt_data_type == SDT_INT
        || slot.dt_data_type == SDT_INT_PTR
        || slot.dt_data_type == SDT_PTR
    {
        let h = unsafe {
            if slot.dt_data_type == SDT_INT {
                (val.int_val as u32) as usize as Handle
            } else {
                val.uintptr_val as Handle
            }
        };
        return if is_window_alive(h) { h } else { ptr::null_mut() };
    }
    let unit = unsafe { val.unit };
    resolve_unit_hwnd(unit.form_id, unit.unit_id, check_valid)
}

/// Resolves the root form `HWND` for `args[0]` (`UnitRef`).
pub fn resolve_form_hwnd(args: &[MDataInf]) -> Handle {
    let Some(slot) = value::arg_at(args, 0) else {
        return ptr::null_mut();
    };
    let unit = unsafe { slot.value.unit };
    let h0 = resolve_unit_hwnd(unit.form_id, 0, true);
    if !h0.is_null() {
        return h0;
    }
    resolve_unit_hwnd(unit.form_id, unit.unit_id, true)
}

/// Returns `true` if `arg` refers to a `窗口` (`WinForm`) rather than a child control.
pub fn is_form_unit_arg(arg: &MDataInf, hwnd: Handle) -> bool {
    let slot = value::copy_slot(arg);
    let unit = unsafe { slot.value.unit };
    if unit.unit_id == 0 || (unit.unit_id & 0xFFFF) == 0 {
        return true;
    }
    if !hwnd.is_null() {
        let hunit = find_hunit_by_hwnd(hwnd);
        if hunit != 0 && find_kind_tag(hunit) == kind_tag::WIN_FORM {
            return true;
        }
    }
    false
}

