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

use edk_abi::{Handle, PropertyKind, PropertyState, UnitProperty};

mod registry;
#[cfg(windows)]
#[allow(non_camel_case_types)]
pub mod win32;

pub use self::registry::*;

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
// 3. Cross-Platform UTF-8 <-> UTF-16 Helpers (stdlib-only)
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
