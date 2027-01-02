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

use edk::abi::{HUnit, Handle};
use edk::ui::WindowHandleBase;

#[cfg(windows)]
use edk::ui::win32::ChildReflectionGuard;

use crate::runtime::ui_common::{self, kind_tag};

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
    crate::runtime::ffi_guard::guard_or_else(
        || w32::DefSubclassProc(hwnd, msg, wparam, lparam),
        || core_common_subclass_proc_inner(hwnd, msg, wparam, lparam, u_id_subclass, dw_ref_data),
    )
}

#[cfg(windows)]
unsafe fn core_common_subclass_proc_inner(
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


mod cwnd_protocol;
mod registration;
#[cfg(all(test, windows))]
mod tests;

pub use cwnd_protocol::*;
pub use registration::*;
