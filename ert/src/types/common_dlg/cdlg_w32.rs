//! 私有 Win32 FFI 定义与 `comdlg32.dll` 按需动态加载（零静态导入）。

#![allow(dead_code, non_camel_case_types, non_snake_case)]

use core::ffi::c_void;
use core::mem::transmute;
use std::sync::OnceLock;

use crate::runtime::ui_common::w32;

pub const LOGPIXELSY: i32 = 90;
pub const FW_BOLD: i32 = 700;
pub const INVALID_FILE_ATTRIBUTES: u32 = 0xFFFF_FFFF;

pub const SRCAND: u32 = 0x0088_00C6;
pub const SRCPAINT: u32 = 0x00EE_0086;
pub const ROP_DSNA: u32 = 0x0022_0326;

pub const OFN_OVERWRITEPROMPT: u32 = 0x0000_0002;
pub const OFN_HIDEREADONLY: u32 = 0x0000_0004;
pub const OFN_NOCHANGEDIR: u32 = 0x0000_0008;
pub const OFN_PATHMUSTEXIST: u32 = 0x0000_0800;
pub const OFN_FILEMUSTEXIST: u32 = 0x0000_1000;
pub const OFN_CREATEPROMPT: u32 = 0x0000_2000;
pub const OFN_EXPLORER: u32 = 0x0008_0000;

pub const CF_SCREENFONTS: u32 = 0x0000_0001;
pub const CF_INITTOLOGFONTSTRUCT: u32 = 0x0000_0040;
pub const CF_EFFECTS: u32 = 0x0000_0100;

pub const HELP_CONTEXT: u32 = 0x0001;
pub const HELP_QUIT: u32 = 0x0002;
pub const HELP_HELPONHELP: u32 = 0x0004;
pub const HELP_CONTEXTPOPUP: u32 = 0x0008;
pub const HELP_FORCEFILE: u32 = 0x0009;
pub const HELP_FINDER: u32 = 0x000B;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct BITMAP {
    pub bmType: i32,
    pub bmWidth: i32,
    pub bmHeight: i32,
    pub bmWidthBytes: i32,
    pub bmPlanes: u16,
    pub bmBitsPixel: u16,
    pub bmBits: *mut c_void,
}

/// Exact `<commdlg.h>` `OPENFILENAMEW` (`pshpack1` on x86, natural alignment on x64).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct OPENFILENAMEW {
    pub lStructSize: w32::DWORD,
    pub hwndOwner: w32::HWND,
    pub hInstance: w32::HINSTANCE,
    pub lpstrFilter: *const u16,
    pub lpstrCustomFilter: *mut u16,
    pub nMaxCustFilter: w32::DWORD,
    pub nFilterIndex: w32::DWORD,
    pub lpstrFile: *mut u16,
    pub nMaxFile: w32::DWORD,
    pub lpstrFileTitle: *mut u16,
    pub nMaxFileTitle: w32::DWORD,
    pub lpstrInitialDir: *const u16,
    pub lpstrTitle: *const u16,
    pub Flags: w32::DWORD,
    pub nFileOffset: u16,
    pub nFileExtension: u16,
    pub lpstrDefExt: *const u16,
    pub lCustData: w32::LPARAM,
    pub lpfnHook: *const c_void,
    pub lpTemplateName: *const u16,
    pub pvReserved: *mut c_void,
    pub dwReserved: w32::DWORD,
    pub FlagsEx: w32::DWORD,
}

/// Exact `<commdlg.h>` `CHOOSECOLORW` (`pshpack1` on x86, natural alignment on x64).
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

/// Exact `<commdlg.h>` `CHOOSEFONTW` (`pshpack1` on x86, natural alignment on x64).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct CHOOSEFONTW {
    pub lStructSize: w32::DWORD,
    pub hwndOwner: w32::HWND,
    pub hDC: w32::HDC,
    pub lpLogFont: *mut w32::LOGFONTW,
    pub iPointSize: i32,
    pub Flags: w32::DWORD,
    pub rgbColors: w32::COLORREF,
    pub lCustData: w32::LPARAM,
    pub lpfnHook: *const c_void,
    pub lpTemplateName: *const u16,
    pub hInstance: w32::HINSTANCE,
    pub lpszStyle: *mut u16,
    pub nFontType: u16,
    pub ___MISSING_ALIGNMENT__: u16,
    pub nSizeMin: i32,
    pub nSizeMax: i32,
}

/// Exact `<commdlg.h>` `PRINTDLGW` (`pshpack1` on x86, natural alignment on x64).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct PRINTDLGW {
    pub lStructSize: w32::DWORD,
    pub hwndOwner: w32::HWND,
    pub hDevMode: w32::HGLOBAL,
    pub hDevNames: w32::HGLOBAL,
    pub hDC: w32::HDC,
    pub Flags: w32::DWORD,
    pub nFromPage: u16,
    pub nToPage: u16,
    pub nMinPage: u16,
    pub nMaxPage: u16,
    pub nCopies: u16,
    pub hInstance: w32::HINSTANCE,
    pub lCustData: w32::LPARAM,
    pub lpfnPrintHook: *const c_void,
    pub lpfnSetupHook: *const c_void,
    pub lpPrintTemplateName: *const u16,
    pub lpSetupTemplateName: *const u16,
    pub hPrintTemplate: w32::HGLOBAL,
    pub hSetupTemplate: w32::HGLOBAL,
}

#[link(name = "kernel32")]
extern "system" {
    pub fn GetFileAttributesW(lp_file_name: *const u16) -> w32::DWORD;
}

#[link(name = "user32")]
extern "system" {
    pub fn WinHelpW(
        hwnd_main: w32::HWND,
        lpsz_help: *const u16,
        u_command: w32::UINT,
        dw_data: usize,
    ) -> w32::BOOL;
    pub fn LoadImageW(
        h_inst: w32::HINSTANCE,
        name: *const u16,
        img_type: w32::UINT,
        cx: i32,
        cy: i32,
        fu_load: w32::UINT,
    ) -> w32::HGDIOBJ;
}

#[link(name = "gdi32")]
extern "system" {
    pub fn GetDeviceCaps(hdc: w32::HDC, index: i32) -> i32;
    pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
    pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> w32::COLORREF;
    pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
}

pub type GetOpenFileNameWFn = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;
pub type GetSaveFileNameWFn = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;
pub type ChooseColorWFn = unsafe extern "system" fn(*mut CHOOSECOLORW) -> w32::BOOL;
pub type ChooseFontWFn = unsafe extern "system" fn(*mut CHOOSEFONTW) -> w32::BOOL;
pub type PrintDlgWFn = unsafe extern "system" fn(*mut PRINTDLGW) -> w32::BOOL;

#[derive(Copy, Clone)]
pub struct ComDlgApi {
    pub get_open_file_name_w: Option<GetOpenFileNameWFn>,
    pub get_save_file_name_w: Option<GetSaveFileNameWFn>,
    pub choose_color_w: Option<ChooseColorWFn>,
    pub choose_font_w: Option<ChooseFontWFn>,
    pub print_dlg_w: Option<PrintDlgWFn>,
}

pub fn comdlg_api() -> &'static ComDlgApi {
    static API: OnceLock<ComDlgApi> = OnceLock::new();
    API.get_or_init(|| unsafe {
        let dll = edk::ui::to_wide_nul("comdlg32.dll");
        let mut hmod = w32::GetModuleHandleW(dll.as_ptr());
        if hmod.is_null() {
            hmod = w32::LoadLibraryW(dll.as_ptr());
        }
        if hmod.is_null() {
            return ComDlgApi {
                get_open_file_name_w: None,
                get_save_file_name_w: None,
                choose_color_w: None,
                choose_font_w: None,
                print_dlg_w: None,
            };
        }
        let load = |name: &[u8]| -> *mut c_void { w32::GetProcAddress(hmod, name.as_ptr()) };
        let p_open = load(b"GetOpenFileNameW\0");
        let p_save = load(b"GetSaveFileNameW\0");
        let p_color = load(b"ChooseColorW\0");
        let p_font = load(b"ChooseFontW\0");
        let p_print = load(b"PrintDlgW\0");
        ComDlgApi {
            get_open_file_name_w: if p_open.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, GetOpenFileNameWFn>(p_open))
            },
            get_save_file_name_w: if p_save.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, GetSaveFileNameWFn>(p_save))
            },
            choose_color_w: if p_color.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, ChooseColorWFn>(p_color))
            },
            choose_font_w: if p_font.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, ChooseFontWFn>(p_font))
            },
            print_dlg_w: if p_print.is_null() {
                None
            } else {
                Some(transmute::<*mut c_void, PrintDlgWFn>(p_print))
            },
        }
    })
}

pub unsafe fn get_open_file_name_w(ofn: *mut OPENFILENAMEW) -> bool {
    match comdlg_api().get_open_file_name_w {
        Some(f) => f(ofn) != 0,
        None => false,
    }
}

pub unsafe fn get_save_file_name_w(ofn: *mut OPENFILENAMEW) -> bool {
    match comdlg_api().get_save_file_name_w {
        Some(f) => f(ofn) != 0,
        None => false,
    }
}

pub unsafe fn choose_color_w(cc: *mut CHOOSECOLORW) -> bool {
    match comdlg_api().choose_color_w {
        Some(f) => f(cc) != 0,
        None => false,
    }
}

pub unsafe fn choose_font_w(cf: *mut CHOOSEFONTW) -> bool {
    match comdlg_api().choose_font_w {
        Some(f) => f(cf) != 0,
        None => false,
    }
}

pub unsafe fn print_dlg_w(pd: *mut PRINTDLGW) -> bool {
    match comdlg_api().print_dlg_w {
        Some(f) => f(pd) != 0,
        None => false,
    }
}
