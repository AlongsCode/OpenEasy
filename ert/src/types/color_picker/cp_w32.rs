use core::ffi::c_void;
use core::mem::transmute;
use std::sync::OnceLock;

use crate::runtime::ui_common::w32;

pub const BS_OWNERDRAW: u32 = 0x0000_000B;

pub const ODS_SELECTED: u32 = 0x0001;
pub const ODS_DISABLED: u32 = 0x0004;
pub const ODS_FOCUS: u32 = 0x0010;

pub const DFC_SCROLL: u32 = 3;
pub const DFCS_SCROLLDOWN: u32 = 0x0001;
pub const DFCS_INACTIVE: u32 = 0x0100;
pub const DFCS_PUSHED: u32 = 0x0200;

pub const SM_CXVSCROLL: i32 = 2;
pub const SM_CYHSCROLL: i32 = 3;
pub const SM_CXEDGE: i32 = 45;
pub const SM_CYEDGE: i32 = 46;

pub const CS_SAVEBITS: u32 = 0x0800;

pub const WM_ACTIVATEAPP: u32 = 0x001C;
pub const WM_NCCREATE: u32 = 0x0081;
pub const WM_CAPTURECHANGED: u32 = 0x0215;

pub const VK_SPACE: usize = 0x20;

pub const COLOR_BTNSHADOW: i32 = 16;
pub const COLOR_BTNHIGHLIGHT: i32 = 20;
pub const COLOR_3DLIGHT: i32 = 22;

pub const WHITE_BRUSH: i32 = 0;
pub const PS_SOLID: i32 = 0;

pub const SPI_GETNONCLIENTMETRICS: u32 = 0x0029;

pub const CC_RGBINIT: u32 = 0x0000_0001;
pub const CC_ANYCOLOR: u32 = 0x0000_0100;

pub const K_MSG_COLOR_SEL_CHANGE: u32 = 0x83E9;
pub const K_MSG_COLOR_DROP_DOWN: u32 = 0x83EA;
pub const K_MSG_COLOR_CLOSE_UP: u32 = 0x83EB;
pub const K_MSG_COLOR_SEL_END_OK: u32 = 0x83EC;
pub const K_MSG_COLOR_SEL_END_CANCEL: u32 = 0x83ED;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct CREATESTRUCTW {
    pub lpCreateParams: *mut c_void,
    pub hInstance: w32::HINSTANCE,
    pub hMenu: w32::HMENU,
    pub hwndParent: w32::HWND,
    pub cy: i32,
    pub cx: i32,
    pub y: i32,
    pub x: i32,
    pub style: i32,
    pub lpszName: *const u16,
    pub lpszClass: *const u16,
    pub dwExStyle: w32::DWORD,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct NONCLIENTMETRICSW {
    pub cbSize: w32::UINT,
    pub iBorderWidth: i32,
    pub iScrollWidth: i32,
    pub iScrollHeight: i32,
    pub iCaptionWidth: i32,
    pub iCaptionHeight: i32,
    pub lfCaptionFont: w32::LOGFONTW,
    pub iSmCaptionWidth: i32,
    pub iSmCaptionHeight: i32,
    pub lfSmCaptionFont: w32::LOGFONTW,
    pub iMenuWidth: i32,
    pub iMenuHeight: i32,
    pub lfMenuFont: w32::LOGFONTW,
    pub lfStatusFont: w32::LOGFONTW,
    pub lfMessageFont: w32::LOGFONTW,
    pub iPaddedBorderWidth: i32,
}

/// Exact `<commdlg.h>` `CHOOSECOLORW` layout (`pshpack1` on x86, natural alignment on x64).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct CHOOSECOLORW {
    pub lStructSize: w32::DWORD,
    pub hwndOwner: w32::HWND,
    pub hInstance: w32::HWND,
    pub rgbResult: w32::COLORREF,
    pub lpCustColors: *mut w32::COLORREF,
    pub Flags: w32::DWORD,
    pub lCustData: w32::LPARAM,
    pub lpfnHook: *const c_void,
    pub lpTemplateName: *const u16,
}

#[link(name = "user32")]
extern "system" {
    pub fn DrawFrameControl(
        hdc: w32::HDC,
        lprc: *mut w32::RECT,
        u_type: w32::UINT,
        u_state: w32::UINT,
    ) -> w32::BOOL;
    pub fn DrawFocusRect(hdc: w32::HDC, lprc: *const w32::RECT) -> w32::BOOL;
    pub fn InflateRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
    pub fn OffsetRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
    pub fn PtInRect(lprc: *const w32::RECT, pt: w32::POINT) -> w32::BOOL;
    pub fn SetCapture(hwnd: w32::HWND) -> w32::HWND;
    pub fn ReleaseCapture() -> w32::BOOL;
    pub fn GetMessagePos() -> w32::DWORD;
    pub fn GetDlgCtrlID(hwnd: w32::HWND) -> i32;
    pub fn SystemParametersInfoW(
        ui_action: w32::UINT,
        ui_param: w32::UINT,
        pv_param: *mut c_void,
        f_win_ini: w32::UINT,
    ) -> w32::BOOL;
}

#[link(name = "gdi32")]
extern "system" {
    pub fn Rectangle(
        hdc: w32::HDC,
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
    ) -> w32::BOOL;
    pub fn GetTextExtentPoint32W(
        hdc: w32::HDC,
        lp_string: *const u16,
        c: i32,
        psizl: *mut w32::SIZE,
    ) -> w32::BOOL;
}

type ChooseColorWFn = unsafe extern "system" fn(*mut CHOOSECOLORW) -> w32::BOOL;

fn resolve_choose_color_w() -> Option<ChooseColorWFn> {
    static FN_PTR: OnceLock<Option<ChooseColorWFn>> = OnceLock::new();
    *FN_PTR.get_or_init(|| unsafe {
        let dll = edk::ui::to_wide_nul("comdlg32.dll");
        let mut hmod = w32::GetModuleHandleW(dll.as_ptr());
        if hmod.is_null() {
            hmod = w32::LoadLibraryW(dll.as_ptr());
        }
        if hmod.is_null() {
            return None;
        }
        let p = w32::GetProcAddress(hmod, b"ChooseColorW\0".as_ptr());
        if p.is_null() {
            None
        } else {
            Some(transmute::<*mut c_void, ChooseColorWFn>(p))
        }
    })
}

pub fn has_choose_color_w() -> bool {
    resolve_choose_color_w().is_some()
}

/// Dynamically calls `comdlg32.dll!ChooseColorW` without any static `comdlg32` import.
pub unsafe fn choose_color_w(cc: *mut CHOOSECOLORW) -> bool {
    match resolve_choose_color_w() {
        Some(f) => f(cc) != 0,
        None => false,
    }
}
