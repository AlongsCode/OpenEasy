//! Win32 UI component support using direct `extern "system"` FFI (no MFC, ATL, or `windows-sys`).
//!
//! - `WindowHandleBase`: opaque `HUNIT` handle wrapper used via `NotifySys 1007..1011` on x86
//!   and x64; on 32-bit Windows (`i686`) it also mirrors `native_raw` at byte offset `+0x1C`
//!   (`CWnd::m_hWnd`) for compatibility with legacy 32-bit `.fne` probes.
//! - `UnitRegistry` + `wrap_hwnd_or_fallback`: thread-safe `HUNIT <-> HWND <-> (form_id, unit_id)`
//!   state mapping that delegates to host `NotifySys(1007)` when available (ERT/`thirdrt/win32`
//!   and legacy MFC hosts) and falls back to an owned `WindowHandleBase`.
//! - Adaptive Message Reflection (`WM_EDK_QUERY_REFLECT` / `WM_EDK_REFLECT_BASE`, matching
//!   `edk/include/edk/os/win32/subclass.hpp`): uses direct container reflection without a parent
//!   subclass on EDK/Win32 containers, and installs a single ref-counted `SetWindowSubclass`
//!   parent reflector on legacy MFC or plain Win32 parents (cleaned up on destroy or reparent).
//! - UTF-8 <-> UTF-16 (`to_wide_nul`, `from_wide`, `from_wide_nul`) helpers.
//! - `#[cfg(windows)] pub mod win32`: minimal raw `extern "system"` Win32 + ComCtl32 FFI.

use core::ffi::{c_char, c_void};
use core::ptr;
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use edk_abi::{
    notify_result, Dword, HUnit, Handle, NotifySys, PropertyKind, PropertyState, UnitProperty,
    UnitRef,
};

use crate::host;

// ============================================================================
// 1. WindowHandleBase (Opaque HUNIT Handle Wrapper + x86 +0x1C Compat Field)
// ============================================================================

/// Opaque `HUNIT` wrapper binding a native window handle (`HWND`),
/// optional user state pointer, and component `kind_tag`.
///
/// On 32-bit Windows (`i686`), mirrors `native_raw` at byte offset `+0x1C`
/// (`CWnd::m_hWnd` in VC6/MFC42) so legacy 32-bit third-party `.fne` libraries
/// (e.g. EXUI++, iext) that read `((CWnd*)hUnit)->m_hWnd` directly work without
/// crashing.
#[repr(C)]
pub struct WindowHandleBase {
    pub native_raw: usize,
    pub user_data: *mut c_void,
    pub kind_tag: u32,
    #[cfg(all(windows, target_pointer_width = "32"))]
    _legacy_mfc_pad: [u32; 4],
    #[cfg(all(windows, target_pointer_width = "32"))]
    pub legacy_mfc_hwnd: usize,
}

#[cfg(all(windows, target_pointer_width = "32"))]
const _: () = {
    assert!(core::mem::offset_of!(WindowHandleBase, legacy_mfc_hwnd) == 0x1C);
};

impl WindowHandleBase {
    #[inline]
    pub const fn new(native_raw: usize, user_data: *mut c_void, kind_tag: u32) -> Self {
        Self {
            native_raw,
            user_data,
            kind_tag,
            #[cfg(all(windows, target_pointer_width = "32"))]
            _legacy_mfc_pad: [0; 4],
            #[cfg(all(windows, target_pointer_width = "32"))]
            legacy_mfc_hwnd: native_raw,
        }
    }

    #[inline]
    pub fn set_hwnd(&mut self, native_raw: usize) {
        self.native_raw = native_raw;
        #[cfg(all(windows, target_pointer_width = "32"))]
        {
            self.legacy_mfc_hwnd = native_raw;
        }
    }

    #[inline]
    pub const fn hwnd(&self) -> Handle {
        self.native_raw as Handle
    }
}

// ============================================================================
// 2. Standard 8 Host Public Property Slots (Indices 0..7 in UNIT_PROPERTY Table)
// ============================================================================

/// Standard 8 fixed host properties shared by every Easy Language window component.
/// Component-specific `GetPropertyData` / `NotifyPropertyChanged` indices start at
/// `0` immediately after these 8 slots.
pub const HOST_PUBLIC_PROPS: [UnitProperty; 8] = [
    UnitProperty {
        name: concat!("左边", "\0").as_ptr() as *const c_char,
        eg_name: concat!("left", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::INT,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("顶边", "\0").as_ptr() as *const c_char,
        eg_name: concat!("top", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::INT,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("宽度", "\0").as_ptr() as *const c_char,
        eg_name: concat!("width", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::INT,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("高度", "\0").as_ptr() as *const c_char,
        eg_name: concat!("height", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::INT,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("标记", "\0").as_ptr() as *const c_char,
        eg_name: concat!("tag", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::TEXT,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("可视", "\0").as_ptr() as *const c_char,
        eg_name: concat!("visible", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::BOOL,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("禁止", "\0").as_ptr() as *const c_char,
        eg_name: concat!("disable", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::BOOL,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
    UnitProperty {
        name: concat!("鼠标指针", "\0").as_ptr() as *const c_char,
        eg_name: concat!("MousePointer", "\0").as_ptr() as *const c_char,
        explain: ptr::null(),
        kind: PropertyKind::CURSOR,
        state: PropertyState::FIXED_SLOT_MASK,
        pick_str: ptr::null(),
    },
];

// ============================================================================
// 3. Thread-Safe UnitRegistry (HUNIT <-> HWND <-> (form_id, unit_id) <-> State)
// ============================================================================

#[derive(Copy, Clone)]
struct UnitEntry {
    hwnd: usize,
    user_data: usize,
    owned_wrapper: usize, // non-zero when we allocated a fallback WindowHandleBase
    form_id: Dword,
    unit_id: Dword,
}

#[derive(Default)]
struct RegistryInner {
    by_hunit: HashMap<HUnit, UnitEntry>,
    by_hwnd: HashMap<usize, HUnit>,
    by_id: HashMap<(Dword, Dword), HUnit>,
}

/// Thread-safe component registry tracking live `HUNIT` instances.
pub struct UnitRegistry {
    inner: Mutex<RegistryInner>,
}

impl Default for UnitRegistry {
    fn default() -> Self {
        Self::new()
    }
}

impl UnitRegistry {
    pub fn new() -> Self {
        Self {
            inner: Mutex::new(RegistryInner::default()),
        }
    }

    /// Registers an existing `(hunit, hwnd, user_data)` tuple directly.
    pub fn register_unit(&self, hunit: HUnit, hwnd: Handle, user_data: *mut c_void) {
        if hunit == 0 {
            return;
        }
        let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        let hwnd_raw = hwnd as usize;
        guard.by_hunit.insert(
            hunit,
            UnitEntry {
                hwnd: hwnd_raw,
                user_data: user_data as usize,
                owned_wrapper: 0,
                form_id: 0,
                unit_id: 0,
            },
        );
        if hwnd_raw != 0 {
            guard.by_hwnd.insert(hwnd_raw, hunit);
        }
    }

    /// Wraps a newly created `HWND` into an Easy Language `HUNIT` and registers it:
    /// 1. Prefers `host::cwnd::wrap_hwnd(hwnd)` (`NotifySys 1007`, standard IDE / `krnln` path).
    /// 2. Falls back to an owned opaque `Box<WindowHandleBase>` when the host does not implement `1007`.
    pub fn register_with_hwnd(
        &self,
        hwnd: Handle,
        user_data: *mut c_void,
        kind_tag: u32,
    ) -> HUnit {
        self.register_with_hwnd_and_id(hwnd, user_data, kind_tag, 0, 0)
    }

    /// Same as `register_with_hwnd`, additionally indexing `(form_id, unit_id)` so
    /// member methods receiving `UnitRef` can always resolve their `HWND` and state.
    pub fn register_with_hwnd_and_id(
        &self,
        hwnd: Handle,
        user_data: *mut c_void,
        kind_tag: u32,
        form_id: Dword,
        unit_id: Dword,
    ) -> HUnit {
        if hwnd.is_null() {
            return 0;
        }
        let host_hunit = host::cwnd::wrap_hwnd(hwnd);
        let (hunit, owned_wrapper) = if host_hunit != 0 {
            (host_hunit, 0usize)
        } else {
            let boxed = Box::new(WindowHandleBase::new(hwnd as usize, user_data, kind_tag));
            let ptr = Box::into_raw(boxed) as usize;
            (ptr as HUnit, ptr)
        };

        let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        let hwnd_raw = hwnd as usize;
        guard.by_hunit.insert(
            hunit,
            UnitEntry {
                hwnd: hwnd_raw,
                user_data: user_data as usize,
                owned_wrapper,
                form_id,
                unit_id,
            },
        );
        guard.by_hwnd.insert(hwnd_raw, hunit);
        if form_id != 0 || unit_id != 0 {
            guard.by_id.insert((form_id, unit_id), hunit);
        }
        hunit
    }

    /// Looks up the `user_data` pointer associated with `hunit`.
    pub fn find_unit(&self, hunit: HUnit) -> *mut c_void {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(entry) = guard.by_hunit.get(&hunit) {
            return entry.user_data as *mut c_void;
        }
        drop(guard);

        // Fallback via host 1010 -> by_hwnd lookup if registered under another wrapper
        let hwnd = host::cwnd::get_hwnd_from_hunit(hunit) as usize;
        if hwnd != 0 {
            let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            if let Some(&mapped_hunit) = guard.by_hwnd.get(&hwnd) {
                if let Some(entry) = guard.by_hunit.get(&mapped_hunit) {
                    return entry.user_data as *mut c_void;
                }
            }
        }
        ptr::null_mut()
    }

    /// Looks up the `user_data` pointer associated with `hwnd`.
    pub fn find_unit_by_hwnd(&self, hwnd: Handle) -> *mut c_void {
        if hwnd.is_null() {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(&hunit) = guard.by_hwnd.get(&(hwnd as usize)) {
            if let Some(entry) = guard.by_hunit.get(&hunit) {
                return entry.user_data as *mut c_void;
            }
        }
        ptr::null_mut()
    }

    /// Looks up the `HWND` associated with `hunit`.
    pub fn find_hwnd(&self, hunit: HUnit) -> Handle {
        if hunit == 0 {
            return ptr::null_mut();
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(entry) = guard.by_hunit.get(&hunit) {
            return entry.hwnd as Handle;
        }
        drop(guard);
        host::cwnd::get_hwnd_from_hunit(hunit)
    }

    /// Looks up the `HUNIT` associated with `(form_id, unit_id)`.
    pub fn find_hunit_by_id(&self, form_id: Dword, unit_id: Dword) -> HUnit {
        if form_id == 0 && unit_id == 0 {
            return 0;
        }
        let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
        guard.by_id.get(&(form_id, unit_id)).copied().unwrap_or(0)
    }

    /// Resolves an Easy Language `UnitRef` (`args[0]` in member methods) to its live `HWND`.
    /// Tries host `NRS_GET_AND_CHECK_UNIT_PTR (2007)` / `NRS_GET_UNIT_PTR (2006)` first,
    /// then falls back to the registry's `(form_id, unit_id)` map.
    pub fn resolve_unit_hwnd(&self, unit: UnitRef) -> Handle {
        let hunit_host = {
            let r1 = host::notify(
                NotifySys::NRS_GET_AND_CHECK_UNIT_PTR,
                unit.form_id as usize,
                unit.unit_id as usize,
            );
            if r1 != 0 && r1 != notify_result::ERR {
                r1
            } else {
                let r2 = host::notify(
                    NotifySys::NRS_GET_UNIT_PTR,
                    unit.form_id as usize,
                    unit.unit_id as usize,
                );
                if r2 != 0 && r2 != notify_result::ERR {
                    r2
                } else {
                    0
                }
            }
        };
        if hunit_host != 0 {
            let hwnd = self.find_hwnd(hunit_host);
            if !hwnd.is_null() {
                return hwnd;
            }
        }
        let local_hunit = self.find_hunit_by_id(unit.form_id, unit.unit_id);
        if local_hunit != 0 {
            return self.find_hwnd(local_hunit);
        }
        ptr::null_mut()
    }

    /// Unregisters `hunit` and frees any fallback `WindowHandleBase` owned by the registry.
    pub fn unregister_unit(&self, hunit: HUnit) -> Option<*mut c_void> {
        if hunit == 0 {
            return None;
        }
        let entry = {
            let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            let entry = guard.by_hunit.remove(&hunit)?;
            if entry.hwnd != 0 && guard.by_hwnd.get(&entry.hwnd) == Some(&hunit) {
                guard.by_hwnd.remove(&entry.hwnd);
            }
            if (entry.form_id != 0 || entry.unit_id != 0)
                && guard.by_id.get(&(entry.form_id, entry.unit_id)) == Some(&hunit)
            {
                guard.by_id.remove(&(entry.form_id, entry.unit_id));
            }
            entry
        };
        if entry.owned_wrapper != 0 {
            unsafe {
                drop(Box::from_raw(entry.owned_wrapper as *mut WindowHandleBase));
            }
        }
        Some(entry.user_data as *mut c_void)
    }

    /// Unregisters the entry bound to `hwnd` (typically invoked during `WM_NCDESTROY`).
    pub fn unregister_by_hwnd(&self, hwnd: Handle) -> Option<*mut c_void> {
        if hwnd.is_null() {
            return None;
        }
        let hunit = {
            let guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            guard.by_hwnd.get(&(hwnd as usize)).copied()
        }?;
        self.unregister_unit(hunit)
    }

    /// Clears all entries and drops any fallback `WindowHandleBase` wrappers owned by the registry.
    pub fn clear_all(&self) {
        let owned: Vec<usize> = {
            let mut guard = self.inner.lock().unwrap_or_else(|e| e.into_inner());
            let list = guard
                .by_hunit
                .values()
                .filter_map(|e| {
                    if e.owned_wrapper != 0 {
                        Some(e.owned_wrapper)
                    } else {
                        None
                    }
                })
                .collect();
            guard.by_hunit.clear();
            guard.by_hwnd.clear();
            guard.by_id.clear();
            list
        };
        for ptr_raw in owned {
            unsafe {
                drop(Box::from_raw(ptr_raw as *mut WindowHandleBase));
            }
        }
    }

    pub fn len(&self) -> usize {
        self.inner
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .by_hunit
            .len()
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
}

static DEFAULT_REGISTRY: OnceLock<UnitRegistry> = OnceLock::new();

/// Returns the default process-wide `UnitRegistry` instance.
#[inline]
pub fn default_registry() -> &'static UnitRegistry {
    DEFAULT_REGISTRY.get_or_init(UnitRegistry::new)
}

#[inline]
pub fn register_unit(hunit: HUnit, hwnd: Handle, user_data: *mut c_void) {
    default_registry().register_unit(hunit, hwnd, user_data);
}

/// Ergonomic wrapper for any Win32 `HWND`: calls host `NotifySys(1007, hwnd, 0)` first
/// (keying `state_ptr` in `default_registry()` by both returned `HUNIT` and `HWND`), and
/// falls back to an owned opaque `WindowHandleBase` if `1007` is unavailable.
#[inline]
pub fn wrap_hwnd_or_fallback(hwnd: Handle, state_ptr: *mut c_void) -> HUnit {
    default_registry().register_with_hwnd(hwnd, state_ptr, 0)
}

/// Same as `wrap_hwnd_or_fallback`, additionally recording `kind_tag` and `(form_id, unit_id)`.
#[inline]
pub fn wrap_hwnd_or_fallback_with_id(
    hwnd: Handle,
    state_ptr: *mut c_void,
    kind_tag: u32,
    form_id: Dword,
    unit_id: Dword,
) -> HUnit {
    default_registry().register_with_hwnd_and_id(hwnd, state_ptr, kind_tag, form_id, unit_id)
}

#[inline]
pub fn find_unit(hunit: HUnit) -> *mut c_void {
    default_registry().find_unit(hunit)
}

#[inline]
pub fn resolve_unit_hwnd(unit: UnitRef) -> Handle {
    default_registry().resolve_unit_hwnd(unit)
}

#[inline]
pub fn unregister_unit(hunit: HUnit) -> Option<*mut c_void> {
    default_registry().unregister_unit(hunit)
}

#[inline]
pub fn clear_all() {
    default_registry().clear_all();
}

// ============================================================================
// 4. Cross-Platform UTF-8 <-> UTF-16 Helpers (stdlib-only)
// ============================================================================

/// Encodes a UTF-8 `&str` into a NUL-terminated UTF-16 `Vec<u16>` suitable for Win32 `*W` APIs.
#[inline]
pub fn to_wide_nul(s: &str) -> Vec<u16> {
    let mut out: Vec<u16> = s.encode_utf16().collect();
    out.push(0);
    out
}

/// Decodes a UTF-16 slice (stopping at the first NUL if present) into a UTF-8 `String`.
#[inline]
pub fn from_wide(wide: &[u16]) -> String {
    let end = wide.iter().position(|&c| c == 0).unwrap_or(wide.len());
    String::from_utf16_lossy(&wide[..end])
}

/// Decodes a NUL-terminated UTF-16 C pointer into a UTF-8 `String`.
///
/// # Safety
/// `ptr` must be null or point to a valid NUL-terminated UTF-16 string.
pub unsafe fn from_wide_nul(ptr: *const u16) -> String {
    if ptr.is_null() {
        return String::new();
    }
    let mut len = 0usize;
    while *ptr.add(len) != 0 {
        len += 1;
    }
    from_wide(core::slice::from_raw_parts(ptr, len))
}

// ============================================================================
// 5. Direct Win32 + ComCtl32 FFI & Adaptive Reflection
// ============================================================================

#[cfg(windows)]
#[allow(non_camel_case_types)]
pub mod win32 {
    use super::{from_wide, to_wide_nul};
    use core::ffi::c_void;
    use core::ptr;
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    pub type HWND = *mut c_void;
    pub type HINSTANCE = *mut c_void;
    pub type HMODULE = *mut c_void;
    pub type HMENU = *mut c_void;
    pub type HICON = *mut c_void;
    pub type HCURSOR = *mut c_void;
    pub type HBRUSH = *mut c_void;
    pub type HPEN = *mut c_void;
    pub type HFONT = *mut c_void;
    pub type HDC = *mut c_void;
    pub type HGDIOBJ = *mut c_void;
    pub type HGLOBAL = *mut c_void;
    pub type WPARAM = usize;
    pub type LPARAM = isize;
    pub type LRESULT = isize;
    pub type UINT_PTR = usize;
    pub type DWORD_PTR = usize;
    pub type BOOL = i32;
    pub type UINT = u32;
    pub type DWORD = u32;
    pub type ATOM = u16;
    pub type COLORREF = u32;

    pub type WNDPROC =
        unsafe extern "system" fn(hwnd: HWND, msg: UINT, wparam: WPARAM, lparam: LPARAM) -> LRESULT;
    pub type SUBCLASSPROC = unsafe extern "system" fn(
        hwnd: HWND,
        msg: UINT,
        wparam: WPARAM,
        lparam: LPARAM,
        u_id_subclass: UINT_PTR,
        dw_ref_data: DWORD_PTR,
    ) -> LRESULT;

    pub const GMEM_MOVEABLE: UINT = 0x0002;
    pub const GMEM_ZEROINIT: UINT = 0x0040;

    pub const CS_VREDRAW: UINT = 0x0001;
    pub const CS_HREDRAW: UINT = 0x0002;
    pub const CS_DBLCLKS: UINT = 0x0008;

    pub const WS_CHILD: DWORD = 0x4000_0000;
    pub const WS_VISIBLE: DWORD = 0x1000_0000;
    pub const WS_CLIPSIBLINGS: DWORD = 0x0400_0000;
    pub const WS_CLIPCHILDREN: DWORD = 0x0200_0000;
    pub const WS_VSCROLL: DWORD = 0x0020_0000;
    pub const WS_BORDER: DWORD = 0x0080_0000;
    pub const WS_TABSTOP: DWORD = 0x0001_0000;
    pub const WS_EX_CLIENTEDGE: DWORD = 0x0000_0200;

    pub const ES_LEFT: DWORD = 0x0000;
    pub const ES_MULTILINE: DWORD = 0x0004;
    pub const ES_AUTOVSCROLL: DWORD = 0x0040;
    pub const ES_AUTOHSCROLL: DWORD = 0x0080;
    pub const ES_NOHIDESEL: DWORD = 0x0100;
    pub const ES_READONLY: DWORD = 0x0800;
    pub const ES_WANTRETURN: DWORD = 0x1000;

    pub const GWLP_USERDATA: i32 = -21;

    pub const WM_DESTROY: UINT = 0x0002;
    pub const WM_PAINT: UINT = 0x000F;
    pub const WM_ERASEBKGND: UINT = 0x0014;
    pub const WM_SHOWWINDOW: UINT = 0x0018;
    pub const WM_DRAWITEM: UINT = 0x002B;
    pub const WM_MEASUREITEM: UINT = 0x002C;
    pub const WM_DELETEITEM: UINT = 0x002D;
    pub const WM_SETFONT: UINT = 0x0030;
    pub const WM_COMPAREITEM: UINT = 0x0039;
    pub const WM_NOTIFY: UINT = 0x004E;
    pub const WM_NCDESTROY: UINT = 0x0082;
    pub const WM_KEYDOWN: UINT = 0x0100;
    pub const WM_CHAR: UINT = 0x0102;
    pub const WM_COMMAND: UINT = 0x0111;
    pub const WM_HSCROLL: UINT = 0x0114;
    pub const WM_VSCROLL: UINT = 0x0115;
    pub const WM_CTLCOLORMSGBOX: UINT = 0x0132;
    pub const WM_CTLCOLOREDIT: UINT = 0x0133;
    pub const WM_CTLCOLORLISTBOX: UINT = 0x0134;
    pub const WM_CTLCOLORBTN: UINT = 0x0135;
    pub const WM_CTLCOLORDLG: UINT = 0x0136;
    pub const WM_CTLCOLORSCROLLBAR: UINT = 0x0137;
    pub const WM_CTLCOLORSTATIC: UINT = 0x0138;
    pub const WM_LBUTTONUP: UINT = 0x0202;
    pub const WM_PRINTCLIENT: UINT = 0x0318;

    pub const VK_RETURN: WPARAM = 0x0D;
    pub const EN_CHANGE: u16 = 0x0300;
    pub const EM_SETSEL: UINT = 0x00B1;
    pub const EM_REPLACESEL: UINT = 0x00C2;
    pub const EM_LIMITTEXT: UINT = 0x00C5;
    pub const EM_SETPASSWORDCHAR: UINT = 0x00CC;
    pub const EM_SETREADONLY: UINT = 0x00CF;
    pub const EM_GETPASSWORDCHAR: UINT = 0x00D2;
    pub const EM_SETCUEBANNER: UINT = 0x1501;

    pub const ODT_MENU: UINT = 1;

    pub const COLOR_WINDOW: i32 = 5;
    pub const COLOR_WINDOWTEXT: i32 = 8;
    pub const COLOR_BTNFACE: i32 = 15;

    pub const TRANSPARENT: i32 = 1;
    pub const OPAQUE: i32 = 2;
    pub const PS_SOLID: i32 = 0;
    pub const FW_NORMAL: i32 = 400;
    pub const FW_SEMIBOLD: i32 = 600;
    pub const DEFAULT_CHARSET: DWORD = 1;
    pub const OUT_DEFAULT_PRECIS: DWORD = 0;
    pub const CLIP_DEFAULT_PRECIS: DWORD = 0;
    pub const CLEARTYPE_QUALITY: DWORD = 5;
    pub const DEFAULT_PITCH: DWORD = 0;
    pub const FF_DONTCARE: DWORD = 0;

    pub const DT_CENTER: UINT = 0x0000_0001;
    pub const DT_VCENTER: UINT = 0x0000_0004;
    pub const DT_SINGLELINE: UINT = 0x0000_0020;
    pub const DT_END_ELLIPSIS: UINT = 0x0000_8000;

    pub const ERROR_CLASS_ALREADY_EXISTS: DWORD = 1410;
    pub const IDC_ARROW_ID: usize = 32512;
    pub const IDC_HAND_ID: usize = 32649;

    pub const ICC_STANDARD_CLASSES: DWORD = 0x0000_4000;
    pub const ICC_WIN95_CLASSES: DWORD = 0x0000_00FF;

    pub const GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS: DWORD = 0x0000_0004;
    pub const GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT: DWORD = 0x0000_0002;

    // ------------------------------------------------------------------------
    // Unified EDK Adaptive Reflection Constants (matches edk/os/win32/subclass.hpp)
    // ------------------------------------------------------------------------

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

    #[inline]
    pub const fn hiword(v: usize) -> u16 {
        ((v >> 16) & 0xFFFF) as u16
    }

    #[inline]
    pub const fn loword(v: usize) -> u16 {
        (v & 0xFFFF) as u16
    }

    #[repr(C)]
    #[derive(Copy, Clone, Debug, Default)]
    pub struct RECT {
        pub left: i32,
        pub top: i32,
        pub right: i32,
        pub bottom: i32,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct PAINTSTRUCT {
        pub hdc: HDC,
        pub f_erase: BOOL,
        pub rc_paint: RECT,
        pub f_restore: BOOL,
        pub f_inc_update: BOOL,
        pub rgb_reserved: [u8; 32],
    }

    impl Default for PAINTSTRUCT {
        fn default() -> Self {
            Self {
                hdc: ptr::null_mut(),
                f_erase: 0,
                rc_paint: RECT::default(),
                f_restore: 0,
                f_inc_update: 0,
                rgb_reserved: [0; 32],
            }
        }
    }

    #[repr(C)]
    pub struct WNDCLASSEXW {
        pub cb_size: UINT,
        pub style: UINT,
        pub lpfn_wnd_proc: Option<WNDPROC>,
        pub cb_cls_extra: i32,
        pub cb_wnd_extra: i32,
        pub h_instance: HINSTANCE,
        pub h_icon: HICON,
        pub h_cursor: HCURSOR,
        pub hbr_background: HBRUSH,
        pub lpsz_menu_name: *const u16,
        pub lpsz_class_name: *const u16,
        pub h_icon_sm: HICON,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct INITCOMMONCONTROLSEX {
        pub dw_size: DWORD,
        pub dw_icc: DWORD,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct NMHDR {
        pub hwnd_from: HWND,
        pub id_from: UINT_PTR,
        pub code: UINT,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct DRAWITEMSTRUCT {
        pub ctl_type: UINT,
        pub ctl_id: UINT,
        pub item_id: UINT,
        pub item_action: UINT,
        pub item_state: UINT,
        pub hwnd_item: HWND,
        pub hdc: HDC,
        pub rc_item: RECT,
        pub item_data: usize,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct MEASUREITEMSTRUCT {
        pub ctl_type: UINT,
        pub ctl_id: UINT,
        pub item_id: UINT,
        pub item_width: UINT,
        pub item_height: UINT,
        pub item_data: usize,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct COMPAREITEMSTRUCT {
        pub ctl_type: UINT,
        pub ctl_id: UINT,
        pub hwnd_item: HWND,
        pub item_id1: UINT,
        pub item_data1: usize,
        pub item_id2: UINT,
        pub item_data2: usize,
        pub dw_locale_id: DWORD,
    }

    #[repr(C)]
    #[derive(Copy, Clone)]
    pub struct DELETEITEMSTRUCT {
        pub ctl_type: UINT,
        pub ctl_id: UINT,
        pub item_id: UINT,
        pub hwnd_item: HWND,
        pub item_data: usize,
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GlobalAlloc(flags: UINT, bytes: usize) -> HGLOBAL;
        pub fn GlobalLock(hmem: HGLOBAL) -> *mut c_void;
        pub fn GlobalUnlock(hmem: HGLOBAL) -> BOOL;
        pub fn GlobalSize(hmem: HGLOBAL) -> usize;
        pub fn GlobalFree(hmem: HGLOBAL) -> HGLOBAL;
        pub fn GetLastError() -> DWORD;
        pub fn GetModuleHandleW(module_name: *const u16) -> HMODULE;
        pub fn GetModuleHandleExW(
            flags: DWORD,
            module_name: *const u16,
            ph_module: *mut HMODULE,
        ) -> BOOL;
    }

    #[link(name = "user32")]
    extern "system" {
        pub fn RegisterClassExW(wc: *const WNDCLASSEXW) -> ATOM;
        pub fn UnregisterClassW(class_name: *const u16, h_instance: HINSTANCE) -> BOOL;
        pub fn CreateWindowExW(
            ex_style: DWORD,
            class_name: *const u16,
            window_name: *const u16,
            style: DWORD,
            x: i32,
            y: i32,
            width: i32,
            height: i32,
            parent: HWND,
            menu: HMENU,
            instance: HINSTANCE,
            param: *mut c_void,
        ) -> HWND;
        pub fn DestroyWindow(hwnd: HWND) -> BOOL;
        pub fn DefWindowProcW(hwnd: HWND, msg: UINT, wparam: WPARAM, lparam: LPARAM) -> LRESULT;
        pub fn SendMessageW(hwnd: HWND, msg: UINT, wparam: WPARAM, lparam: LPARAM) -> LRESULT;
        pub fn GetParent(hwnd: HWND) -> HWND;
        pub fn GetDlgItem(h_dlg: HWND, n_id_dlg_item: i32) -> HWND;
        pub fn IsWindow(hwnd: HWND) -> BOOL;
        pub fn InvalidateRect(hwnd: HWND, rect: *const RECT, erase: BOOL) -> BOOL;
        pub fn GetClientRect(hwnd: HWND, rect: *mut RECT) -> BOOL;
        pub fn GetWindowTextLengthW(hwnd: HWND) -> i32;
        pub fn GetWindowTextW(hwnd: HWND, lp_string: *mut u16, n_max_count: i32) -> i32;
        pub fn SetWindowTextW(hwnd: HWND, lp_string: *const u16) -> BOOL;
        pub fn GetSysColor(n_index: i32) -> DWORD;
        pub fn GetSysColorBrush(n_index: i32) -> HBRUSH;
        pub fn LoadCursorW(instance: HINSTANCE, cursor_name: *const u16) -> HCURSOR;
        pub fn BeginPaint(hwnd: HWND, ps: *mut PAINTSTRUCT) -> HDC;
        pub fn EndPaint(hwnd: HWND, ps: *const PAINTSTRUCT) -> BOOL;
        pub fn FillRect(hdc: HDC, lprc: *const RECT, hbr: HBRUSH) -> i32;
        pub fn DrawTextW(
            hdc: HDC,
            lpch_text: *const u16,
            cch_text: i32,
            lprc: *mut RECT,
            format: UINT,
        ) -> i32;
        #[cfg(target_pointer_width = "64")]
        pub fn GetWindowLongPtrW(hwnd: HWND, index: i32) -> isize;
        #[cfg(target_pointer_width = "64")]
        pub fn SetWindowLongPtrW(hwnd: HWND, index: i32, new_long: isize) -> isize;
        #[cfg(target_pointer_width = "32")]
        pub fn GetWindowLongW(hwnd: HWND, index: i32) -> i32;
        #[cfg(target_pointer_width = "32")]
        pub fn SetWindowLongW(hwnd: HWND, index: i32, new_long: i32) -> i32;
    }

    #[link(name = "gdi32")]
    extern "system" {
        pub fn CreateSolidBrush(color: COLORREF) -> HBRUSH;
        pub fn CreatePen(style: i32, width: i32, color: COLORREF) -> HPEN;
        pub fn SelectObject(hdc: HDC, obj: HGDIOBJ) -> HGDIOBJ;
        pub fn DeleteObject(obj: HGDIOBJ) -> BOOL;
        pub fn RoundRect(
            hdc: HDC,
            left: i32,
            top: i32,
            right: i32,
            bottom: i32,
            width: i32,
            height: i32,
        ) -> BOOL;
        pub fn SetBkMode(hdc: HDC, mode: i32) -> i32;
        pub fn SetBkColor(hdc: HDC, color: COLORREF) -> COLORREF;
        pub fn SetTextColor(hdc: HDC, color: COLORREF) -> COLORREF;
        pub fn CreateFontW(
            height: i32,
            width: i32,
            escapement: i32,
            orientation: i32,
            weight: i32,
            italic: DWORD,
            underline: DWORD,
            strike_out: DWORD,
            char_set: DWORD,
            out_precision: DWORD,
            clip_precision: DWORD,
            quality: DWORD,
            pitch_and_family: DWORD,
            face_name: *const u16,
        ) -> HFONT;
    }

    #[link(name = "comctl32")]
    extern "system" {
        pub fn InitCommonControlsEx(picce: *const INITCOMMONCONTROLSEX) -> BOOL;
        pub fn SetWindowSubclass(
            hwnd: HWND,
            pfn_subclass: SUBCLASSPROC,
            u_id_subclass: UINT_PTR,
            dw_ref_data: DWORD_PTR,
        ) -> BOOL;
        pub fn RemoveWindowSubclass(
            hwnd: HWND,
            pfn_subclass: SUBCLASSPROC,
            u_id_subclass: UINT_PTR,
        ) -> BOOL;
        pub fn DefSubclassProc(
            hwnd: HWND,
            msg: UINT,
            wparam: WPARAM,
            lparam: LPARAM,
        ) -> LRESULT;
    }

    /// Ensures ComCtl32 common controls are initialized.
    pub fn ensure_common_controls() {
        let icex = INITCOMMONCONTROLSEX {
            dw_size: core::mem::size_of::<INITCOMMONCONTROLSEX>() as DWORD,
            dw_icc: ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES,
        };
        unsafe {
            let _ = InitCommonControlsEx(&icex);
        }
    }

    #[inline]
    pub unsafe fn get_window_user_data(hwnd: HWND) -> isize {
        #[cfg(target_pointer_width = "64")]
        {
            GetWindowLongPtrW(hwnd, GWLP_USERDATA)
        }
        #[cfg(target_pointer_width = "32")]
        {
            GetWindowLongW(hwnd, GWLP_USERDATA) as isize
        }
    }

    #[inline]
    pub unsafe fn set_window_user_data(hwnd: HWND, val: isize) -> isize {
        #[cfg(target_pointer_width = "64")]
        {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, val)
        }
        #[cfg(target_pointer_width = "32")]
        {
            SetWindowLongW(hwnd, GWLP_USERDATA, val as i32) as isize
        }
    }

    /// Reads a Win32 window's text via `GetWindowTextLengthW` / `GetWindowTextW` into UTF-8.
    pub unsafe fn get_window_text_utf8(hwnd: HWND) -> String {
        if hwnd.is_null() || IsWindow(hwnd) == 0 {
            return String::new();
        }
        let len = GetWindowTextLengthW(hwnd);
        if len <= 0 {
            return String::new();
        }
        let mut buf = vec![0u16; (len as usize) + 1];
        let copied = GetWindowTextW(hwnd, buf.as_mut_ptr(), buf.len() as i32);
        if copied <= 0 {
            return String::new();
        }
        from_wide(&buf[..copied as usize])
    }

    /// Sets a Win32 window's text from a UTF-8 `&str` via `SetWindowTextW`.
    pub unsafe fn set_window_text_utf8(hwnd: HWND, text: &str) -> bool {
        if hwnd.is_null() || IsWindow(hwnd) == 0 {
            return false;
        }
        let wide = to_wide_nul(text);
        SetWindowTextW(hwnd, wide.as_ptr()) != 0
    }

    /// Returns the `HMODULE` containing the given code/data address (falls back to process module).
    pub unsafe fn current_module_from_addr(addr: *const c_void) -> HMODULE {
        let mut hmod: HMODULE = ptr::null_mut();
        let ok = GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            addr as *const u16,
            &mut hmod,
        );
        if ok != 0 && !hmod.is_null() {
            hmod
        } else {
            GetModuleHandleW(ptr::null())
        }
    }

    /// RAII wrapper for a Win32 GDI handle (`HBRUSH`, `HPEN`, `HFONT`, etc.).
    pub struct ScopedGdiObj(pub HGDIOBJ);

    impl Drop for ScopedGdiObj {
        fn drop(&mut self) {
            if !self.0.is_null() {
                unsafe {
                    DeleteObject(self.0);
                }
                self.0 = ptr::null_mut();
            }
        }
    }

    // ------------------------------------------------------------------------
    // Adaptive Message Reflection (Fast Path + Ref-Counted Fallback Path)
    // ------------------------------------------------------------------------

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
}
