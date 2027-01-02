//! Raw Win32, GDI, and ComCtl32 FFI bindings and window/GDI helper utilities.

use core::ffi::c_void;
use core::ptr;

use crate::ui::{from_wide, to_wide_nul};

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
