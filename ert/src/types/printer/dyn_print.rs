//! Dynamic `comdlg32.dll` & `winspool.drv` ABI + Loaders (ZERO static links).

#![allow(dead_code, non_camel_case_types, non_snake_case)]

use core::ffi::c_void;
use core::mem::zeroed;
use core::ptr;
use std::sync::OnceLock;

use edk::abi::Handle;
use edk::ui::{from_wide as from_utf16, to_wide_nul as to_utf16};

use crate::runtime::ui_common::w32;

pub const PD_SELECTION: u32 = 0x0000_0001;
pub const PD_PAGENUMS: u32 = 0x0000_0002;
pub const PD_NOSELECTION: u32 = 0x0000_0004;
pub const PD_NOPAGENUMS: u32 = 0x0000_0008;
pub const PD_COLLATE: u32 = 0x0000_0010;
pub const PD_PRINTTOFILE: u32 = 0x0000_0020;
pub const PD_RETURNDEFAULT: u32 = 0x0000_0400;
pub const PD_USEDEVMODECOPIESANDCOLLATE: u32 = 0x0004_0000;

pub const OFN_OVERWRITEPROMPT: u32 = 0x0000_0002;
pub const OFN_HIDEREADONLY: u32 = 0x0000_0004;
pub const OFN_EXPLORER: u32 = 0x0008_0000;

pub const DM_ORIENTATION: u32 = 0x0000_0001;
pub const DM_PAPERSIZE: u32 = 0x0000_0002;
pub const DM_PAPERLENGTH: u32 = 0x0000_0004;
pub const DM_PAPERWIDTH: u32 = 0x0000_0008;
pub const DM_COPIES: u32 = 0x0000_0100;
pub const DM_COLLATE: u32 = 0x0000_8000;
pub const DM_FORMNAME: u32 = 0x0001_0000;

pub const DMORIENT_PORTRAIT: i16 = 1;
pub const DMORIENT_LANDSCAPE: i16 = 2;
pub const DMPAPER_USER: i16 = 256;
pub const DMCOLLATE_TRUE: i16 = 1;

pub const DM_OUT_BUFFER: u32 = 2;
pub const DM_IN_BUFFER: u32 = 8;

pub const CCHFORMNAME: usize = 32;

pub const STANDARD_RIGHTS_REQUIRED: u32 = 0x000F_0000;
pub const PRINTER_ACCESS_ADMINISTER: u32 = 0x0000_0004;
pub const PRINTER_ACCESS_USE: u32 = 0x0000_0008;
pub const PRINTER_ALL_ACCESS: u32 =
    STANDARD_RIGHTS_REQUIRED | PRINTER_ACCESS_ADMINISTER | PRINTER_ACCESS_USE;

pub const FORM_USER: u32 = 0;

/// Exact Win32 `PRINTDLGW` (`commdlg.h`: `pshpack1` on x86 -> 66 bytes; default align on x64 -> 120 bytes).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct PRINTDLGW {
    pub lStructSize: u32,
    pub hwndOwner: w32::HWND,
    pub hDevMode: Handle,
    pub hDevNames: Handle,
    pub hDC: w32::HDC,
    pub Flags: u32,
    pub nFromPage: u16,
    pub nToPage: u16,
    pub nMinPage: u16,
    pub nMaxPage: u16,
    pub nCopies: u16,
    pub hInstance: w32::HINSTANCE,
    pub lCustData: isize,
    pub lpfnPrintHook: *const c_void,
    pub lpfnSetupHook: *const c_void,
    pub lpPrintTemplateName: *const u16,
    pub lpSetupTemplateName: *const u16,
    pub hPrintTemplate: Handle,
    pub hSetupTemplate: Handle,
}

impl Default for PRINTDLGW {
    fn default() -> Self {
        unsafe { zeroed() }
    }
}

/// Exact Win32 `OPENFILENAMEW` (`commdlg.h`: `pshpack1` on x86 -> 88 bytes; default align on x64 -> 152 bytes).
#[cfg_attr(target_pointer_width = "32", repr(C, packed(1)))]
#[cfg_attr(target_pointer_width = "64", repr(C))]
#[derive(Copy, Clone)]
pub struct OPENFILENAMEW {
    pub lStructSize: u32,
    pub hwndOwner: w32::HWND,
    pub hInstance: w32::HINSTANCE,
    pub lpstrFilter: *const u16,
    pub lpstrCustomFilter: *mut u16,
    pub nMaxCustFilter: u32,
    pub nFilterIndex: u32,
    pub lpstrFile: *mut u16,
    pub nMaxFile: u32,
    pub lpstrFileTitle: *mut u16,
    pub nMaxFileTitle: u32,
    pub lpstrInitialDir: *const u16,
    pub lpstrTitle: *const u16,
    pub Flags: u32,
    pub nFileOffset: u16,
    pub nFileExtension: u16,
    pub lpstrDefExt: *const u16,
    pub lCustData: isize,
    pub lpfnHook: *const c_void,
    pub lpTemplateName: *const u16,
    pub pvReserved: *mut c_void,
    pub dwReserved: u32,
    pub FlagsEx: u32,
}

impl Default for OPENFILENAMEW {
    fn default() -> Self {
        unsafe { zeroed() }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct DEVNAMES {
    pub wDriverOffset: u16,
    pub wDeviceOffset: u16,
    pub wOutputOffset: u16,
    pub wDefault: u16,
}

/// Exact Win32 `DEVMODEW` (220 bytes on both x86 and x64).
#[repr(C)]
#[derive(Copy, Clone)]
pub struct DEVMODEW {
    pub dmDeviceName: [u16; 32],
    pub dmSpecVersion: u16,
    pub dmDriverVersion: u16,
    pub dmSize: u16,
    pub dmDriverExtra: u16,
    pub dmFields: u32,
    pub dmOrientation: i16,
    pub dmPaperSize: i16,
    pub dmPaperLength: i16,
    pub dmPaperWidth: i16,
    pub dmScale: i16,
    pub dmCopies: i16,
    pub dmDefaultSource: i16,
    pub dmPrintQuality: i16,
    pub dmColor: i16,
    pub dmDuplex: i16,
    pub dmYResolution: i16,
    pub dmTTOption: i16,
    pub dmCollate: i16,
    pub dmFormName: [u16; 32],
    pub dmLogPixels: u16,
    pub dmBitsPerPel: u32,
    pub dmPelsWidth: u32,
    pub dmPelsHeight: u32,
    pub dmDisplayFlags: u32,
    pub dmDisplayFrequency: u32,
    pub dmICMMethod: u32,
    pub dmICMIntent: u32,
    pub dmMediaType: u32,
    pub dmDitherType: u32,
    pub dmReserved1: u32,
    pub dmReserved2: u32,
    pub dmPanningWidth: u32,
    pub dmPanningHeight: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct PRINTER_DEFAULTSW {
    pub pDatatype: *mut u16,
    pub pDevMode: *mut DEVMODEW,
    pub DesiredAccess: u32,
}

impl Default for PRINTER_DEFAULTSW {
    fn default() -> Self {
        Self {
            pDatatype: ptr::null_mut(),
            pDevMode: ptr::null_mut(),
            DesiredAccess: 0,
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct FORM_INFO_1W {
    pub Flags: u32,
    pub pName: *mut u16,
    pub Size: w32::SIZE,
    pub ImageableArea: w32::RECT,
}

impl Default for FORM_INFO_1W {
    fn default() -> Self {
        Self {
            Flags: 0,
            pName: ptr::null_mut(),
            Size: w32::SIZE::default(),
            ImageableArea: w32::RECT::default(),
        }
    }
}

pub type FnPrintDlgW = unsafe extern "system" fn(*mut PRINTDLGW) -> w32::BOOL;
pub type FnGetSaveFileNameW = unsafe extern "system" fn(*mut OPENFILENAMEW) -> w32::BOOL;

pub type FnGetDefaultPrinterW = unsafe extern "system" fn(*mut u16, *mut u32) -> w32::BOOL;
pub type FnOpenPrinterW =
    unsafe extern "system" fn(*mut u16, *mut Handle, *mut PRINTER_DEFAULTSW) -> w32::BOOL;
pub type FnClosePrinter = unsafe extern "system" fn(Handle) -> w32::BOOL;
pub type FnDocumentPropertiesW = unsafe extern "system" fn(
    w32::HWND,
    Handle,
    *mut u16,
    *mut DEVMODEW,
    *mut DEVMODEW,
    u32,
) -> i32;
pub type FnAddFormW = unsafe extern "system" fn(Handle, u32, *mut u8) -> w32::BOOL;
pub type FnSetFormW = unsafe extern "system" fn(Handle, *mut u16, u32, *mut u8) -> w32::BOOL;
pub type FnDeleteFormW = unsafe extern "system" fn(Handle, *mut u16) -> w32::BOOL;
pub type FnGetFormW =
    unsafe extern "system" fn(Handle, *mut u16, u32, *mut u8, u32, *mut u32) -> w32::BOOL;
pub type FnEnumFormsW =
    unsafe extern "system" fn(Handle, u32, *mut u8, u32, *mut u32, *mut u32) -> w32::BOOL;

pub struct ComDlgApi {
    pub print_dlg_w: Option<FnPrintDlgW>,
    pub get_save_file_name_w: Option<FnGetSaveFileNameW>,
}

pub struct WinSpoolApi {
    pub get_default_printer_w: Option<FnGetDefaultPrinterW>,
    pub open_printer_w: Option<FnOpenPrinterW>,
    pub close_printer: Option<FnClosePrinter>,
    pub document_properties_w: Option<FnDocumentPropertiesW>,
    pub add_form_w: Option<FnAddFormW>,
    pub set_form_w: Option<FnSetFormW>,
    pub delete_form_w: Option<FnDeleteFormW>,
    pub get_form_w: Option<FnGetFormW>,
    pub enum_forms_w: Option<FnEnumFormsW>,
}

static COMDLG_API: OnceLock<ComDlgApi> = OnceLock::new();
static WINSPOOL_API: OnceLock<WinSpoolApi> = OnceLock::new();

unsafe fn load_proc<T>(hmod: w32::HMODULE, name: &[u8]) -> Option<T> {
    if hmod.is_null() {
        return None;
    }
    let p = w32::GetProcAddress(hmod, name.as_ptr());
    if p.is_null() {
        None
    } else {
        Some(core::mem::transmute_copy(&p))
    }
}

pub fn comdlg() -> &'static ComDlgApi {
    COMDLG_API.get_or_init(|| unsafe {
        let wname = to_utf16("comdlg32.dll");
        let hmod = w32::LoadLibraryW(wname.as_ptr());
        ComDlgApi {
            print_dlg_w: load_proc(hmod, b"PrintDlgW\0"),
            get_save_file_name_w: load_proc(hmod, b"GetSaveFileNameW\0"),
        }
    })
}

pub fn winspool() -> &'static WinSpoolApi {
    WINSPOOL_API.get_or_init(|| unsafe {
        let wname = to_utf16("winspool.drv");
        let hmod = w32::LoadLibraryW(wname.as_ptr());
        WinSpoolApi {
            get_default_printer_w: load_proc(hmod, b"GetDefaultPrinterW\0"),
            open_printer_w: load_proc(hmod, b"OpenPrinterW\0"),
            close_printer: load_proc(hmod, b"ClosePrinter\0"),
            document_properties_w: load_proc(hmod, b"DocumentPropertiesW\0"),
            add_form_w: load_proc(hmod, b"AddFormW\0"),
            set_form_w: load_proc(hmod, b"SetFormW\0"),
            delete_form_w: load_proc(hmod, b"DeleteFormW\0"),
            get_form_w: load_proc(hmod, b"GetFormW\0"),
            enum_forms_w: load_proc(hmod, b"EnumFormsW\0"),
        }
    })
}

pub unsafe fn wide_z_from_ptr(p: *const u16) -> Vec<u16> {
    if p.is_null() {
        return Vec::new();
    }
    let mut len = 0usize;
    while *p.add(len) != 0 {
        len += 1;
        if len > 4096 {
            break;
        }
    }
    if len == 0 {
        return Vec::new();
    }
    let mut v = Vec::with_capacity(len + 1);
    for i in 0..len {
        v.push(*p.add(i));
    }
    v.push(0);
    v
}

pub unsafe fn string_from_wide_ptr(p: *const u16) -> String {
    let wz = wide_z_from_ptr(p);
    if wz.is_empty() {
        String::new()
    } else {
        from_utf16(&wz)
    }
}

pub unsafe fn get_default_printer_wide_z() -> Vec<u16> {
    let Some(f) = winspool().get_default_printer_w else {
        return Vec::new();
    };
    let mut len: u32 = 0;
    let _ = f(ptr::null_mut(), &mut len);
    if len == 0 {
        return Vec::new();
    }
    let mut buf = vec![0u16; len as usize];
    if f(buf.as_mut_ptr(), &mut len) == 0 {
        return Vec::new();
    }
    while buf.len() > 1 && buf[buf.len() - 2] == 0 {
        buf.pop();
    }
    if buf.is_empty() || *buf.last().unwrap_or(&1) != 0 {
        buf.push(0);
    }
    if buf.len() <= 1 {
        Vec::new()
    } else {
        buf
    }
}
