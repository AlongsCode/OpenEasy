//! & automatic 12-common-event (`-1..-12`) hook manager for `ert`.
//!   foreign/third-party `HWND` passed to `NotifyLib 1007` automatically receive our
//!   lightweight ComCtl32 `SetWindowSubclass` (`CORE_COMMON_SUBCLASS_ID`), dispatching:
//!     * All 12 Easy Language common events (`-1..-12`, honoring return `0` veto and
//!       `WM_CHAR` substitution),
//!     * `Esc` / `Enter` / `Tab` dialog key routing to the root `WinForm`,
//!     * Adaptive child-to-parent reflection reparent tracking (`WM_SHOWWINDOW`),
//!     * Clean registry unbinding, state teardown, and `NRS_UNIT_DESTROIED` on `WM_NCDESTROY`.

use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use edk::abi::{
    notify_result, HUnit, Handle, MDataInf, NotifyLib, NotifyParam, NotifyRet, NotifySys,
    SDT_INT, SDT_INT_PTR, SDT_NULL, SDT_PTR,
};
use edk::ui::WindowHandleBase;

#[cfg(windows)]
use edk::ui::win32::ChildReflectionGuard;

use crate::runtime::ui_common::{self, kind_tag};
use crate::runtime::value;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

/// Optional `NotifyLib` extension code allowing a host or foreign library to bind
/// `(form_id, unit_id, in_design_mode)` onto an existing `HUNIT` created via `1007`.
///
/// Wire contract: `NotifyLib(1015, hunit, &ForeignUnitMeta as usize) -> 1 (ok) / 0 (fail)`.
pub const NAS_BIND_UNIT_META: i32 = 1015;

/// C-ABI metadata payload accepted by `NotifyLib(1015, hunit, &meta)` or optional
/// `NotifyLib(1007, hwnd, &meta)`.
#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct ForeignUnitMeta {
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: i32,
}

/// Component-specific window message handler invoked by `core_common_subclass_proc`
/// BEFORE the default 12 common events. Return `Some(lresult)` to consume the message,
/// or `None` to fall through to the 12 common events and `DefSubclassProc`.
pub type UnitMsgHandler = unsafe fn(
    state: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize>;

/// Predicate indicating whether a component consumes `VK_ESCAPE` / `VK_RETURN` / `VK_TAB`
/// natively (preventing root `WinForm` dialog-key interception).
pub type UnitWantsKeyFn = unsafe fn(state: *mut c_void, vk: u32) -> bool;

/// Optional hook invoked during `WM_NCDESTROY` right before `drop_fn(state)`.
pub type UnitNcDestroyFn = unsafe fn(state: *mut c_void, hwnd: Handle);

/// Destructor freeing the component's boxed state pointer.
pub type UnitDropFn = unsafe fn(state: *mut c_void);

#[cfg(windows)]
const CORE_COMMON_SUBCLASS_ID: usize = 0x4B52_4355; // 'KRCU'

#[inline]
fn is_window_alive(hwnd: Handle) -> bool {
    if hwnd.is_null() {
        return false;
    }
    #[cfg(windows)]
    unsafe {
        w32::IsWindow(hwnd) != 0
    }
    #[cfg(not(windows))]
    {
        true
    }
}

#[inline]
fn destroy_window_if_alive(hwnd: Handle) {
    #[cfg(windows)]
    unsafe {
        if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
            w32::DestroyWindow(hwnd);
        }
    }
    #[cfg(not(windows))]
    {
        let _ = hwnd;
    }
}

struct OwnedWrapper(*mut WindowHandleBase);
unsafe impl Send for OwnedWrapper {}

impl Drop for OwnedWrapper {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                drop(Box::from_raw(self.0));
            }
            self.0 = ptr::null_mut();
        }
    }
}

#[cfg(windows)]
struct SendReflectGuard(ChildReflectionGuard);
#[cfg(windows)]
unsafe impl Send for SendReflectGuard {}

struct CoreUnitRecord {
    wrapper: OwnedWrapper,
    hwnd: usize,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    kind_tag: u32,
    is_container: bool,
    initial_parent: usize,
    state_ptr: usize,
    msg_handler: Option<UnitMsgHandler>,
    wants_dialog_key: Option<UnitWantsKeyFn>,
    on_nc_destroy: Option<UnitNcDestroyFn>,
    drop_fn: Option<UnitDropFn>,
    #[cfg(windows)]
    reflect_guard: Option<SendReflectGuard>,
    subclass_installed: bool,
}

#[derive(Copy, Clone)]
struct DispatchSnapshot {
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    kind_tag: u32,
    is_container: bool,
    state_ptr: *mut c_void,
    msg_handler: Option<UnitMsgHandler>,
    wants_dialog_key: Option<UnitWantsKeyFn>,
    has_reflect_guard: bool,
}

#[inline]
fn default_is_container(tag: u32) -> bool {
    tag == kind_tag::WIN_FORM
}

#[inline]
fn capture_initial_parent(hwnd: Handle) -> usize {
    #[cfg(windows)]
    {
        if hwnd.is_null() {
            0
        } else {
            unsafe { w32::GetParent(hwnd) as usize }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = hwnd;
        0
    }
}

#[derive(Default)]
struct HostRegistry {
    live: HashMap<HUnit, CoreUnitRecord>,
    by_hwnd: HashMap<usize, HUnit>,
    by_id: HashMap<(u32, u32), HUnit>,
    forms_by_id: HashMap<u32, HUnit>,
}

fn registry() -> &'static Mutex<HostRegistry> {
    static REG: OnceLock<Mutex<HostRegistry>> = OnceLock::new();
    REG.get_or_init(|| Mutex::new(HostRegistry::default()))
}

fn remove_id_links(g: &mut HostRegistry, hunit: HUnit, form_id: u32, unit_id: u32) {
    if form_id != 0 {
        if g.by_id.get(&(form_id, unit_id)).copied() == Some(hunit) {
            g.by_id.remove(&(form_id, unit_id));
        }
        if g.forms_by_id.get(&form_id).copied() == Some(hunit) {
            g.forms_by_id.remove(&form_id);
        }
    }
}

fn insert_id_links(g: &mut HostRegistry, hunit: HUnit, form_id: u32, unit_id: u32, tag: u32) {
    if form_id != 0 {
        g.by_id.insert((form_id, unit_id), hunit);
        if tag == kind_tag::WIN_FORM {
            g.forms_by_id.insert(form_id, hunit);
        }
    }
}

unsafe fn drop_record_resources(rec: CoreUnitRecord, hwnd_for_nc: Handle, fire_destroyed: bool) {
    #[cfg(windows)]
    {
        drop(rec.reflect_guard);
    }
    if let Some(nc) = rec.on_nc_destroy {
        if !hwnd_for_nc.is_null() {
            nc(rec.state_ptr as *mut c_void, hwnd_for_nc);
        }
    }
    if let Some(df) = rec.drop_fn {
        if rec.state_ptr != 0 {
            df(rec.state_ptr as *mut c_void);
        }
    }
    drop(rec.wrapper);
    if fire_destroyed && rec.form_id != 0 && !rec.in_design_mode {
        let uid = if rec.kind_tag == kind_tag::WIN_FORM {
            0
        } else {
            rec.unit_id
        };
        ui_common::notify_unit_destroyed(rec.form_id, uid);
    }
}

// 1. Unified Core Common-Event Subclass Procedure (`-1..-12` + Dialog Keys)

#[cfg(windows)]
unsafe fn read_foreign_prop_ids(hwnd: Handle) -> (u32, u32, bool) {
    static PROP_FORM: OnceLock<Vec<u16>> = OnceLock::new();
    static PROP_UNIT: OnceLock<Vec<u16>> = OnceLock::new();
    static PROP_DESIGN: OnceLock<Vec<u16>> = OnceLock::new();
    let pf = PROP_FORM.get_or_init(|| edk::ui::to_wide_nul("EDK_FORM_ID"));
    let pu = PROP_UNIT.get_or_init(|| edk::ui::to_wide_nul("EDK_UNIT_ID"));
    let pd = PROP_DESIGN.get_or_init(|| edk::ui::to_wide_nul("EDK_DESIGN_MODE"));

    let fid = w32::GetPropW(hwnd, pf.as_ptr()) as usize as u32;
    let uid = w32::GetPropW(hwnd, pu.as_ptr()) as usize as u32;
    let design = (w32::GetPropW(hwnd, pd.as_ptr()) as usize) != 0;
    (fid, uid, design)
}

#[cfg(windows)]
unsafe extern "system" fn core_common_subclass_proc(
    hwnd: w32::HWND,
    msg: w32::UINT,
    wparam: w32::WPARAM,
    lparam: w32::LPARAM,
    u_id_subclass: w32::UINT_PTR,
    dw_ref_data: w32::DWORD_PTR,
) -> w32::LRESULT {
    let hunit = dw_ref_data as HUnit;

    if msg == w32::WM_NCDESTROY {
        let _ = w32::RemoveWindowSubclass(hwnd, core_common_subclass_proc, u_id_subclass);
        let removed = {
            let mut g = registry().lock().unwrap_or_else(|e| e.into_inner());
            let rec_opt = g.live.remove(&hunit);
            if let Some(ref rec) = rec_opt {
                if rec.hwnd != 0 && g.by_hwnd.get(&rec.hwnd).copied() == Some(hunit) {
                    g.by_hwnd.remove(&rec.hwnd);
                }
                remove_id_links(&mut g, hunit, rec.form_id, rec.unit_id);
            } else if let Some(mapped) = g.by_hwnd.remove(&(hwnd as usize)) {
                if let Some(rec) = g.live.remove(&mapped) {
                    remove_id_links(&mut g, mapped, rec.form_id, rec.unit_id);
                    drop(g);
                    drop_record_resources(rec, hwnd, true);
                    return w32::DefSubclassProc(hwnd, msg, wparam, lparam);
                }
            }
            rec_opt
        };
        if let Some(rec) = removed {
            drop_record_resources(rec, hwnd, true);
        }
        return w32::DefSubclassProc(hwnd, msg, wparam, lparam);
    }

    let snap_opt = {
        let g = registry().lock().unwrap_or_else(|e| e.into_inner());
        g.live.get(&hunit).map(|rec| DispatchSnapshot {
            form_id: rec.form_id,
            unit_id: rec.unit_id,
            in_design_mode: rec.in_design_mode,
            kind_tag: rec.kind_tag,
            is_container: rec.is_container,
            state_ptr: rec.state_ptr as *mut c_void,
            msg_handler: rec.msg_handler,
            wants_dialog_key: rec.wants_dialog_key,
            has_reflect_guard: rec.reflect_guard.is_some(),
        })
    };

    let Some(mut snap) = snap_opt else {
        return w32::DefSubclassProc(hwnd, msg, wparam, lparam);
    };

    // Detect SetParent reparenting on WM_SHOWWINDOW for child controls.
    if msg == w32::WM_SHOWWINDOW && snap.has_reflect_guard {
        check_parent_change_for_hwnd(hwnd);
    }

    // Dynamic SetPropW fallback for raw foreign 1007 HWNDs whose (form_id, unit_id) was set via Win32 props.
    if snap.form_id == 0 {
        let (pf, pu, pd) = read_foreign_prop_ids(hwnd);
        if pf != 0 {
            snap.form_id = pf;
            snap.unit_id = pu;
            snap.in_design_mode = pd;
        }
    }

    // 0. Unified container reflection + runtime SetParent forwarding for any unit marked with
    //    `DataTypeState::CONTAINER` (0x80) that lacks a built-in `msg_handler` (e.g., third-party
    //    FNE containers; built-in containers invoke `handle_container_reflect` in their handler).
    if snap.is_container && snap.msg_handler.is_none() {
        if let Some(lr) = ui_common::handle_container_reflect(hwnd, msg, wparam, lparam) {
            return lr;
        }
    }

    // 1. Component-specific message handler (WinForm / EditBox / Label / Button / ...)
    if let Some(handler) = snap.msg_handler {
        if !snap.state_ptr.is_null() {
            if let Some(lr) = handler(snap.state_ptr, hwnd, msg, wparam, lparam) {
                if ui_common::is_reflected_msg(msg) {
                    ui_common::mark_reflected_handled(hwnd, msg);
                }
                return lr;
            }
        }
    }

    // 2. Unified Easy Language 12 Common Events (-1..-12) & Dialog Key Routing (runtime mode)
    if !snap.in_design_mode && snap.form_id != 0 {
        match msg {
            w32::WM_SETFOCUS => {
                let _ = ui_common::fire_unit_event_full(snap.form_id, snap.unit_id, -7, &[]);
            }
            w32::WM_KILLFOCUS => {
                let _ = ui_common::fire_unit_event_full(snap.form_id, snap.unit_id, -8, &[]);
            }
            w32::WM_KEYDOWN | w32::WM_SYSKEYDOWN => {
                if msg == w32::WM_KEYDOWN {
                    let vk = wparam as u32;
                    let is_dlg_key =
                        vk == (w32::VK_ESCAPE as u32) || vk == (w32::VK_RETURN as u32) || vk == (w32::VK_TAB as u32);
                    if is_dlg_key {
                        let wants = snap
                            .wants_dialog_key
                            .map(|f| !snap.state_ptr.is_null() && f(snap.state_ptr, vk))
                            .unwrap_or(false);
                        if !wants {
                            let ctrl = w32::GetKeyState(w32::VK_CONTROL) < 0;
                            let alt = w32::GetKeyState(w32::VK_MENU) < 0;
                            let shift = w32::GetKeyState(w32::VK_SHIFT) < 0;
                            let eligible = if vk == (w32::VK_TAB as u32) {
                                !ctrl && !alt
                            } else {
                                !ctrl && !alt && !shift
                            };
                            if eligible {
                                let h_root = if snap.kind_tag == kind_tag::WIN_FORM {
                                    hwnd
                                } else {
                                    w32::GetAncestor(hwnd, w32::GA_ROOT)
                                };
                                if !h_root.is_null() && w32::IsWindow(h_root) != 0 {
                                    let wp = (vk as usize) | if shift { 0x10000 } else { 0 };
                                    if w32::SendMessageW(
                                        h_root,
                                        ui_common::K_MSG_DIALOG_KEY,
                                        wp,
                                        hwnd as isize,
                                    ) != 0
                                    {
                                        return 0;
                                    }
                                }
                            }
                        }
                    }
                }
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    snap.form_id,
                    snap.unit_id,
                    -9,
                    &[(wparam & 0x1FFF) as i32, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return 0;
                }
            }
            w32::WM_KEYUP | w32::WM_SYSKEYUP => {
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    snap.form_id,
                    snap.unit_id,
                    -10,
                    &[(wparam & 0x1FFF) as i32, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return 0;
                }
            }
            w32::WM_CHAR => {
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    snap.form_id,
                    snap.unit_id,
                    -11,
                    &[wparam as i32],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return 0;
                }
                if handled && has_ret && ret != (wparam as i32) {
                    return w32::DefSubclassProc(hwnd, msg, (ret as u32) as usize, lparam);
                }
            }
            w32::WM_MOUSEWHEEL => {
                let delta = (((wparam >> 16) as u16) as i16) as i32 / w32::WHEEL_DELTA;
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    snap.form_id,
                    snap.unit_id,
                    -12,
                    &[delta, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return 0;
                }
            }
            w32::WM_LBUTTONDOWN
            | w32::WM_LBUTTONUP
            | w32::WM_LBUTTONDBLCLK
            | w32::WM_RBUTTONDOWN
            | w32::WM_RBUTTONUP
            | w32::WM_MOUSEMOVE => {
                let ev_idx = match msg {
                    w32::WM_LBUTTONDOWN => -1,
                    w32::WM_LBUTTONUP => -2,
                    w32::WM_LBUTTONDBLCLK => -3,
                    w32::WM_RBUTTONDOWN => -4,
                    w32::WM_RBUTTONUP => -5,
                    _ => -6,
                };
                let x = ((lparam as u16) as i16) as i32;
                let y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    snap.form_id,
                    snap.unit_id,
                    ev_idx,
                    &[x, y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return 0;
                }
            }
            _ => {}
        }
    }

    if msg == w32::WM_PRINTCLIENT && wparam != 0 {
        // Defensive guard for all hosted native Win32 controls (e.g. ComCtl32 v6
        // BS_GROUPBOX / SysTabControl32) whose default WM_PRINTCLIENT clobbers the
        // caller's selected HFONT during DrawThemeParentBackground.
        let hdc = wparam as Handle;
        let saved = w32::SaveDC(hdc);
        let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
        if saved != 0 {
            w32::RestoreDC(hdc, saved);
        }
        return lr;
    }

    w32::DefSubclassProc(hwnd, msg, wparam, lparam)
}

#[cfg(windows)]
fn install_core_subclass(hwnd: Handle, hunit: HUnit) -> bool {
    if hwnd.is_null() || hunit == 0 {
        return false;
    }
    unsafe {
        w32::SetWindowSubclass(
            hwnd,
            core_common_subclass_proc,
            CORE_COMMON_SUBCLASS_ID,
            hunit,
        ) != 0
    }
}

#[cfg(windows)]
fn remove_core_subclass(hwnd: Handle) {
    if !hwnd.is_null() && is_window_alive(hwnd) {
        unsafe {
            let _ = w32::RemoveWindowSubclass(
                hwnd,
                core_common_subclass_proc,
                CORE_COMMON_SUBCLASS_ID,
            );
        }
    }
}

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

#[cfg(all(test, windows))]
mod tests {
    use super::*;

    const PRF_CLIENT: isize = 0x0000_0004;
    const OBJ_FONT: u32 = 6;
    const SYSTEM_FONT: i32 = 13;

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
        fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
    }

    #[link(name = "user32")]
    extern "system" {
        fn DefWindowProcW(hwnd: w32::HWND, msg: u32, wp: usize, lp: isize) -> isize;
    }

    unsafe extern "system" fn font_clobber_wnd_proc(
        hwnd: w32::HWND,
        msg: u32,
        wparam: usize,
        lparam: isize,
    ) -> isize {
        if msg == w32::WM_PRINTCLIENT && wparam != 0 {
            // Simulate ComCtl32 v6 Button_Paint resetting DC font to SYSTEM_FONT.
            let sys_font = w32::GetStockObject(SYSTEM_FONT);
            w32::SelectObject(wparam as Handle, sys_font);
            return 0;
        }
        DefWindowProcW(hwnd, msg, wparam, lparam)
    }

    #[test]
    fn core_common_subclass_wm_printclient_restores_clobbered_font() {
        unsafe {
            use std::sync::Once;
            static REG: Once = Once::new();
            REG.call_once(|| {
                let cls = edk::ui::to_wide_nul("_EL_TestFontClobberCtrl");
                let wc = w32::WNDCLASSEXW {
                    cb_size: core::mem::size_of::<w32::WNDCLASSEXW>() as u32,
                    style: 0,
                    lpfn_wnd_proc: Some(font_clobber_wnd_proc),
                    cb_cls_extra: 0,
                    cb_wnd_extra: 0,
                    h_instance: ui_common::current_hmodule(),
                    h_icon: ptr::null_mut(),
                    h_cursor: ptr::null_mut(),
                    hbr_background: ptr::null_mut(),
                    lpsz_menu_name: ptr::null(),
                    lpsz_class_name: cls.as_ptr(),
                    h_icon_sm: ptr::null_mut(),
                };
                w32::RegisterClassExW(&wc);
            });

            let hwnd = ui_common::create_window_utf8(
                0,
                "_EL_TestFontClobberCtrl",
                "",
                w32::WS_POPUP,
                0,
                0,
                120,
                80,
                ptr::null_mut(),
                ptr::null_mut(),
            );
            assert!(!hwnd.is_null());

            let hunit = register_native_unit(
                hwnd,
                ptr::null_mut(),
                0,
                0,
                true,
                0x5453_5431,
                Box::new(0u32),
                None,
                None,
                None,
            );
            assert_ne!(hunit, 0);

            let hdc = w32::CreateCompatibleDC(ptr::null_mut());
            assert!(!hdc.is_null());
            let bmp = CreateCompatibleBitmap(hdc, 120, 80);
            assert!(!bmp.is_null());
            let old_bmp = w32::SelectObject(hdc, bmp);

            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            let sys_font = w32::GetStockObject(SYSTEM_FONT);
            assert_ne!(def_font, sys_font);

            let prev_font = w32::SelectObject(hdc, def_font);
            w32::SendMessageW(hwnd, w32::WM_PRINTCLIENT, hdc as usize, PRF_CLIENT);
            assert_eq!(
                GetCurrentObject(hdc, OBJ_FONT),
                def_font,
                "core_common_subclass_proc must restore caller HFONT after WM_PRINTCLIENT"
            );

            w32::SelectObject(hdc, prev_font);
            w32::SelectObject(hdc, old_bmp);
            w32::DeleteObject(bmp);
            w32::DeleteDC(hdc);
            w32::DestroyWindow(hwnd);
        }
    }
}
