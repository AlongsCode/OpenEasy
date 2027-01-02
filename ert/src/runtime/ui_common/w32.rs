//! Comprehensive Pure-Win32 FFI (`pub mod w32`).

#![allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]

use core::ffi::c_void;
use core::ptr;

pub use edk::ui::win32::{
    BeginPaint, CreateFontW, CreatePen, CreateSolidBrush, CreateWindowExW, DefSubclassProc,
    DefWindowProcW, DeleteObject, DestroyWindow, DrawTextW, EndPaint, FillRect, GetClientRect,
    GetDlgItem, GetLastError, GetModuleHandleExW, GetModuleHandleW, GetParent, GetSysColor,
    GetSysColorBrush, GetWindowTextLengthW, GetWindowTextW, GlobalAlloc, GlobalFree, GlobalLock,
    GlobalSize, GlobalUnlock, InitCommonControlsEx, InvalidateRect, IsWindow, LoadCursorW,
    RegisterClassExW, RemoveWindowSubclass, RoundRect, SelectObject, SendMessageW, SetBkColor,
    SetBkMode, SetTextColor, SetWindowSubclass, SetWindowTextW, UnregisterClassW, ATOM, BOOL,
    COLORREF, COMPAREITEMSTRUCT, DELETEITEMSTRUCT, DRAWITEMSTRUCT, DWORD, DWORD_PTR, HBRUSH, HDC,
    HFONT, HGDIOBJ, HGLOBAL, HICON, HINSTANCE, HMENU, HMODULE, HPEN, HWND, INITCOMMONCONTROLSEX,
    LPARAM, LRESULT, MEASUREITEMSTRUCT, NMHDR, PAINTSTRUCT, RECT, SUBCLASSPROC, UINT, UINT_PTR,
    WNDCLASSEXW, WNDPROC, WPARAM,
};

pub type HBITMAP = *mut c_void;
pub type HRGN = *mut c_void;
pub type HCURSOR = *mut c_void;

// Memory / GMEM
pub const GMEM_MOVEABLE: UINT = 0x0002;

// Class styles
pub const CS_VREDRAW: UINT = 0x0001;
pub const CS_HREDRAW: UINT = 0x0002;
pub const CS_DBLCLKS: UINT = 0x0008;

// Window styles
pub const WS_OVERLAPPED: DWORD = 0x0000_0000;
pub const WS_POPUP: DWORD = 0x8000_0000;
pub const WS_CHILD: DWORD = 0x4000_0000;
pub const WS_MINIMIZE: DWORD = 0x2000_0000;
pub const WS_VISIBLE: DWORD = 0x1000_0000;
pub const WS_DISABLED: DWORD = 0x0800_0000;
pub const WS_CLIPSIBLINGS: DWORD = 0x0400_0000;
pub const WS_CLIPCHILDREN: DWORD = 0x0200_0000;
pub const WS_MAXIMIZE: DWORD = 0x0100_0000;
pub const WS_CAPTION: DWORD = 0x00C0_0000;
pub const WS_BORDER: DWORD = 0x0080_0000;
pub const WS_DLGFRAME: DWORD = 0x0040_0000;
pub const WS_VSCROLL: DWORD = 0x0020_0000;
pub const WS_HSCROLL: DWORD = 0x0010_0000;
pub const WS_SYSMENU: DWORD = 0x0008_0000;
pub const WS_THICKFRAME: DWORD = 0x0004_0000;
pub const WS_GROUP: DWORD = 0x0002_0000;
pub const WS_TABSTOP: DWORD = 0x0001_0000;
pub const WS_MINIMIZEBOX: DWORD = 0x0002_0000;
pub const WS_MAXIMIZEBOX: DWORD = 0x0001_0000;

// Extended window styles
pub const WS_EX_DLGMODALFRAME: DWORD = 0x0000_0001;
pub const WS_EX_TOPMOST: DWORD = 0x0000_0008;
pub const WS_EX_TRANSPARENT: DWORD = 0x0000_0020;
pub const WS_EX_TOOLWINDOW: DWORD = 0x0000_0080;
pub const WS_EX_WINDOWEDGE: DWORD = 0x0000_0100;
pub const WS_EX_CLIENTEDGE: DWORD = 0x0000_0200;
pub const WS_EX_STATICEDGE: DWORD = 0x0002_0000;
pub const WS_EX_APPWINDOW: DWORD = 0x0004_0000;

// Edit styles & messages
pub const ES_LEFT: DWORD = 0x0000;
pub const ES_CENTER: DWORD = 0x0001;
pub const ES_RIGHT: DWORD = 0x0002;
pub const ES_MULTILINE: DWORD = 0x0004;
pub const ES_UPPERCASE: DWORD = 0x0008;
pub const ES_LOWERCASE: DWORD = 0x0010;
pub const ES_PASSWORD: DWORD = 0x0020;
pub const ES_AUTOVSCROLL: DWORD = 0x0040;
pub const ES_AUTOHSCROLL: DWORD = 0x0080;
pub const ES_NOHIDESEL: DWORD = 0x0100;
pub const ES_READONLY: DWORD = 0x0800;
pub const ES_WANTRETURN: DWORD = 0x1000;
pub const ES_NUMBER: DWORD = 0x2000;

pub const EM_GETSEL: UINT = 0x00B0;
pub const EM_SETSEL: UINT = 0x00B1;
pub const EM_REPLACESEL: UINT = 0x00C2;
pub const EM_LIMITTEXT: UINT = 0x00C5;
pub const EM_SETPASSWORDCHAR: UINT = 0x00CC;
pub const EM_SETREADONLY: UINT = 0x00CF;
pub const EM_GETPASSWORDCHAR: UINT = 0x00D2;
pub const EM_SETCUEBANNER: UINT = 0x1501;

pub const EN_SETFOCUS: u16 = 0x0100;
pub const EN_KILLFOCUS: u16 = 0x0200;
pub const EN_CHANGE: u16 = 0x0300;
pub const EN_UPDATE: u16 = 0x0400;

// Button styles & messages
pub const BS_PUSHBUTTON: DWORD = 0x0000_0000;
pub const BS_DEFPUSHBUTTON: DWORD = 0x0000_0001;
pub const BS_TYPEMASK: DWORD = 0x0000_000F;
pub const BS_ICON: DWORD = 0x0000_0040;
pub const BS_BITMAP: DWORD = 0x0000_0080;
pub const BS_LEFT: DWORD = 0x0000_0100;
pub const BS_RIGHT: DWORD = 0x0000_0200;
pub const BS_CENTER: DWORD = 0x0000_0300;
pub const BS_TOP: DWORD = 0x0000_0400;
pub const BS_BOTTOM: DWORD = 0x0000_0800;
pub const BS_VCENTER: DWORD = 0x0000_0C00;
pub const BS_MULTILINE: DWORD = 0x0000_2000;
pub const BS_FLAT: DWORD = 0x0000_8000;
pub const BM_SETSTYLE: UINT = 0x00F4;
pub const BM_CLICK: UINT = 0x00F5;
pub const BM_SETIMAGE: UINT = 0x00F7;
pub const BN_CLICKED: u16 = 0;

// UpDown (Spin) constants
pub const UDS_WRAP: DWORD = 0x0001;
pub const UDS_SETBUDDYINT: DWORD = 0x0002;
pub const UDS_ALIGNRIGHT: DWORD = 0x0004;
pub const UDS_ALIGNLEFT: DWORD = 0x0008;
pub const UDS_AUTOBUDDY: DWORD = 0x0010;
pub const UDS_ARROWKEYS: DWORD = 0x0020;
pub const UDS_HORZ: DWORD = 0x0040;
pub const UDS_NOTHOUSANDS: DWORD = 0x0080;
pub const UDM_SETRANGE: UINT = 0x0400 + 101;
pub const UDM_SETBUDDY: UINT = 0x0400 + 105;
pub const UDM_SETRANGE32: UINT = 0x0400 + 111;
pub const UDN_DELTAPOS: UINT = 0u32.wrapping_sub(722);

// Common messages
pub const WM_NULL: UINT = 0x0000;
pub const WM_DESTROY: UINT = 0x0002;
pub const WM_MOVE: UINT = 0x0003;
pub const WM_SIZE: UINT = 0x0005;
pub const WM_ACTIVATE: UINT = 0x0006;
pub const WM_SETFOCUS: UINT = 0x0007;
pub const WM_KILLFOCUS: UINT = 0x0008;
pub const WM_PAINT: UINT = 0x000F;
pub const WM_CLOSE: UINT = 0x0010;
pub const WM_QUERYENDSESSION: UINT = 0x0011;
pub const WM_ERASEBKGND: UINT = 0x0014;
pub const WM_SHOWWINDOW: UINT = 0x0018;
pub const WM_DRAWITEM: UINT = 0x002B;
pub const WM_MEASUREITEM: UINT = 0x002C;
pub const WM_DELETEITEM: UINT = 0x002D;
pub const WM_SETFONT: UINT = 0x0030;
pub const WM_COMPAREITEM: UINT = 0x0039;
pub const WM_NOTIFY: UINT = 0x004E;
pub const WM_CONTEXTMENU: UINT = 0x007B;
pub const WM_SETICON: UINT = 0x0080;
pub const WM_NCDESTROY: UINT = 0x0082;
pub const WM_NCHITTEST: UINT = 0x0084;
pub const WM_NCACTIVATE: UINT = 0x0086;
pub const WM_KEYDOWN: UINT = 0x0100;
pub const WM_KEYUP: UINT = 0x0101;
pub const WM_CHAR: UINT = 0x0102;
pub const WM_SYSKEYDOWN: UINT = 0x0104;
pub const WM_SYSKEYUP: UINT = 0x0105;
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
pub const WM_MOUSEMOVE: UINT = 0x0200;
pub const WM_LBUTTONDOWN: UINT = 0x0201;
pub const WM_LBUTTONUP: UINT = 0x0202;
pub const WM_LBUTTONDBLCLK: UINT = 0x0203;
pub const WM_RBUTTONDOWN: UINT = 0x0204;
pub const WM_RBUTTONUP: UINT = 0x0205;
pub const WM_MOUSEWHEEL: UINT = 0x020A;
pub const WM_PRINTCLIENT: UINT = 0x0318;
pub const WM_APP: UINT = 0x8000;

// Virtual keys
pub const VK_BACK: WPARAM = 0x08;
pub const VK_TAB: WPARAM = 0x09;
pub const VK_RETURN: WPARAM = 0x0D;
pub const VK_SHIFT: i32 = 0x10;
pub const VK_CONTROL: i32 = 0x11;
pub const VK_MENU: i32 = 0x12;
pub const VK_ESCAPE: WPARAM = 0x1B;
pub const VK_LEFT: WPARAM = 0x25;
pub const VK_UP: WPARAM = 0x26;
pub const VK_RIGHT: WPARAM = 0x27;
pub const VK_DOWN: WPARAM = 0x28;
pub const VK_DELETE: WPARAM = 0x2E;

// Window Long indices
pub const GWL_STYLE: i32 = -16;
pub const GWL_EXSTYLE: i32 = -20;
pub const GWLP_HWNDPARENT: i32 = -8;
pub const GWLP_ID: i32 = -12;
pub const GWLP_USERDATA: i32 = -21;

// SWP / SW / HWND_*
pub const SWP_NOSIZE: UINT = 0x0001;
pub const SWP_NOMOVE: UINT = 0x0002;
pub const SWP_NOZORDER: UINT = 0x0004;
pub const SWP_NOREDRAW: UINT = 0x0008;
pub const SWP_NOACTIVATE: UINT = 0x0010;
pub const SWP_FRAMECHANGED: UINT = 0x0020;
pub const SWP_DRAWFRAME: UINT = 0x0020;
pub const SWP_SHOWWINDOW: UINT = 0x0040;
pub const SWP_HIDEWINDOW: UINT = 0x0080;

pub const SW_HIDE: i32 = 0;
pub const SW_SHOWNORMAL: i32 = 1;
pub const SW_SHOWMINIMIZED: i32 = 2;
pub const SW_MAXIMIZE: i32 = 3;
pub const SW_SHOWNOACTIVATE: i32 = 4;
pub const SW_SHOW: i32 = 5;
pub const SW_MINIMIZE: i32 = 6;
pub const SW_SHOWNA: i32 = 8;
pub const SW_RESTORE: i32 = 9;

pub const HWND_TOP: HWND = 0isize as HWND;
pub const HWND_BOTTOM: HWND = 1isize as HWND;
pub const HWND_TOPMOST: HWND = (-1isize) as HWND;
pub const HWND_NOTOPMOST: HWND = (-2isize) as HWND;
pub const HWND_MESSAGE: HWND = (-3isize) as HWND;

// Misc User32 constants
pub const GA_ROOT: UINT = 2;
pub const GW_HWNDNEXT: UINT = 2;
pub const GW_OWNER: UINT = 4;
pub const WA_INACTIVE: u16 = 0;
pub const HTCLIENT: LRESULT = 1;
pub const HTCAPTION: LRESULT = 2;
pub const ICON_SMALL: WPARAM = 0;
pub const ICON_BIG: WPARAM = 1;
pub const IMAGE_BITMAP: UINT = 0;
pub const IMAGE_ICON: UINT = 1;
pub const LR_DEFAULTCOLOR: UINT = 0x0000;
pub const SM_CXSCREEN: i32 = 0;
pub const SM_CYSCREEN: i32 = 1;
pub const SM_CXICON: i32 = 11;
pub const SM_CXSMICON: i32 = 49;
pub const SC_MOVE: UINT = 0xF010;
pub const MF_BYCOMMAND: UINT = 0x0000;
pub const TPM_RIGHTBUTTON: UINT = 0x0002;
pub const TPM_RIGHTALIGN: UINT = 0x0008;
pub const WHEEL_DELTA: i32 = 120;
pub const ODT_MENU: UINT = 1;
pub const COLOR_WINDOW: i32 = 5;
pub const COLOR_WINDOWTEXT: i32 = 8;
pub const COLOR_BTNFACE: i32 = 15;
pub const COLOR_BTNTEXT: i32 = 18;
pub const COLOR_GRAYTEXT: i32 = 17;

// DrawText flags
pub const DT_TOP: UINT = 0x0000_0000;
pub const DT_LEFT: UINT = 0x0000_0000;
pub const DT_CENTER: UINT = 0x0000_0001;
pub const DT_RIGHT: UINT = 0x0000_0002;
pub const DT_VCENTER: UINT = 0x0000_0004;
pub const DT_BOTTOM: UINT = 0x0000_0008;
pub const DT_WORDBREAK: UINT = 0x0000_0010;
pub const DT_SINGLELINE: UINT = 0x0000_0020;
pub const DT_EXPANDTABS: UINT = 0x0000_0040;
pub const DT_CALCRECT: UINT = 0x0000_0400;
pub const DT_NOPREFIX: UINT = 0x0000_0800;
pub const DT_EDITCONTROL: UINT = 0x0000_2000;
pub const DT_END_ELLIPSIS: UINT = 0x0000_8000;

// GDI constants
pub const NULL_BRUSH: i32 = 5;
pub const DEFAULT_GUI_FONT: i32 = 17;
pub const TRANSPARENT: i32 = 1;
pub const OPAQUE: i32 = 2;
pub const SRCCOPY: DWORD = 0x00CC_0020;
pub const COLORONCOLOR: i32 = 3;
pub const HALFTONE: i32 = 4;
pub const BI_RGB: DWORD = 0;
pub const DIB_RGB_COLORS: UINT = 0;
pub const AC_SRC_OVER: u8 = 0x00;
pub const AC_SRC_ALPHA: u8 = 0x01;
pub const RGN_OR: i32 = 2;
pub const RGN_DIFF: i32 = 4;
pub const RGN_ERROR: i32 = 0;
pub const RDH_RECTANGLES: DWORD = 1;
pub const DEFAULT_CHARSET: u8 = 1;
pub const OUT_DEFAULT_PRECIS: u8 = 0;
pub const CLIP_DEFAULT_PRECIS: u8 = 0;
pub const PROOF_QUALITY: u8 = 2;
pub const DEFAULT_PITCH: u8 = 0;
pub const BDR_RAISEDOUTER: UINT = 0x0001;
pub const BDR_SUNKENOUTER: UINT = 0x0002;
pub const BDR_RAISEDINNER: UINT = 0x0004;
pub const BDR_SUNKENINNER: UINT = 0x0008;
pub const EDGE_RAISED: UINT = BDR_RAISEDOUTER | BDR_RAISEDINNER;
pub const EDGE_SUNKEN: UINT = BDR_SUNKENOUTER | BDR_SUNKENINNER;
pub const EDGE_ETCHED: UINT = BDR_SUNKENOUTER | BDR_RAISEDINNER;
pub const EDGE_BUMP: UINT = BDR_RAISEDOUTER | BDR_SUNKENINNER;
pub const BF_RECT: UINT = 0x000F;

// ICC flags
pub const ICC_LISTVIEW_CLASSES: DWORD = 0x0000_0001;
pub const ICC_TREEVIEW_CLASSES: DWORD = 0x0000_0002;
pub const ICC_BAR_CLASSES: DWORD = 0x0000_0004;
pub const ICC_TAB_CLASSES: DWORD = 0x0000_0008;
pub const ICC_UPDOWN_CLASS: DWORD = 0x0000_0010;
pub const ICC_PROGRESS_CLASS: DWORD = 0x0000_0020;
pub const ICC_WIN95_CLASSES: DWORD = 0x0000_00FF;
pub const ICC_DATE_CLASSES: DWORD = 0x0000_0100;
pub const ICC_STANDARD_CLASSES: DWORD = 0x0000_4000;

// Shell_NotifyIconW constants
pub const NIM_ADD: DWORD = 0x0000_0000;
pub const NIM_MODIFY: DWORD = 0x0000_0001;
pub const NIM_DELETE: DWORD = 0x0000_0002;
pub const NIF_MESSAGE: UINT = 0x0000_0001;
pub const NIF_ICON: UINT = 0x0000_0002;
pub const NIF_TIP: UINT = 0x0000_0004;

pub const CP_UTF8: UINT = 65001;
pub const MB_ERR_INVALID_CHARS: DWORD = 0x0000_0008;
pub const RDW_INVALIDATE: UINT = 0x0001;
pub const RDW_ERASE: UINT = 0x0004;
pub const RDW_ALLCHILDREN: UINT = 0x0080;
pub const RDW_UPDATENOW: UINT = 0x0100;
pub const RDW_FRAME: UINT = 0x0400;

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct POINT {
    pub x: i32,
    pub y: i32,
}

#[repr(C)]
#[derive(Copy, Clone, Debug, Default)]
pub struct SIZE {
    pub cx: i32,
    pub cy: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct LOGFONTA {
    pub lfHeight: i32,
    pub lfWidth: i32,
    pub lfEscapement: i32,
    pub lfOrientation: i32,
    pub lfWeight: i32,
    pub lfItalic: u8,
    pub lfUnderline: u8,
    pub lfStrikeOut: u8,
    pub lfCharSet: u8,
    pub lfOutPrecision: u8,
    pub lfClipPrecision: u8,
    pub lfQuality: u8,
    pub lfPitchAndFamily: u8,
    pub lfFaceName: [u8; 32],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct LOGFONTW {
    pub lfHeight: i32,
    pub lfWidth: i32,
    pub lfEscapement: i32,
    pub lfOrientation: i32,
    pub lfWeight: i32,
    pub lfItalic: u8,
    pub lfUnderline: u8,
    pub lfStrikeOut: u8,
    pub lfCharSet: u8,
    pub lfOutPrecision: u8,
    pub lfClipPrecision: u8,
    pub lfQuality: u8,
    pub lfPitchAndFamily: u8,
    pub lfFaceName: [u16; 32],
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct BITMAPINFOHEADER {
    pub biSize: DWORD,
    pub biWidth: i32,
    pub biHeight: i32,
    pub biPlanes: u16,
    pub biBitCount: u16,
    pub biCompression: DWORD,
    pub biSizeImage: DWORD,
    pub biXPelsPerMeter: i32,
    pub biYPelsPerMeter: i32,
    pub biClrUsed: DWORD,
    pub biClrImportant: DWORD,
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct RGBQUAD {
    pub rgbBlue: u8,
    pub rgbGreen: u8,
    pub rgbRed: u8,
    pub rgbReserved: u8,
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct BITMAPINFO {
    pub bmiHeader: BITMAPINFOHEADER,
    pub bmiColors: [RGBQUAD; 1],
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct BLENDFUNCTION {
    pub BlendOp: u8,
    pub BlendFlags: u8,
    pub SourceConstantAlpha: u8,
    pub AlphaFormat: u8,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct ICONINFO {
    pub fIcon: BOOL,
    pub xHotspot: DWORD,
    pub yHotspot: DWORD,
    pub hbmMask: HBITMAP,
    pub hbmColor: HBITMAP,
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct RGNDATAHEADER {
    pub dwSize: DWORD,
    pub iType: DWORD,
    pub nCount: DWORD,
    pub nRgnSize: DWORD,
    pub rcBound: RECT,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct NMUPDOWN {
    pub hdr: NMHDR,
    pub iPos: i32,
    pub iDelta: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct NOTIFYICONDATAW {
    pub cbSize: DWORD,
    pub hWnd: HWND,
    pub uID: UINT,
    pub uFlags: UINT,
    pub uCallbackMessage: UINT,
    pub hIcon: HICON,
    pub szTip: [u16; 128],
    pub dwState: DWORD,
    pub dwStateMask: DWORD,
    pub szInfo: [u16; 256],
    pub uTimeoutOrVersion: UINT,
    pub szInfoTitle: [u16; 64],
    pub dwInfoFlags: DWORD,
    pub guidItem: [u8; 16],
    pub hBalloonIcon: HICON,
}

impl Default for NOTIFYICONDATAW {
    fn default() -> Self {
        Self {
            cbSize: core::mem::size_of::<Self>() as DWORD,
            hWnd: ptr::null_mut(),
            uID: 0,
            uFlags: 0,
            uCallbackMessage: 0,
            hIcon: ptr::null_mut(),
            szTip: [0u16; 128],
            dwState: 0,
            dwStateMask: 0,
            szInfo: [0u16; 256],
            uTimeoutOrVersion: 0,
            szInfoTitle: [0u16; 64],
            dwInfoFlags: 0,
            guidItem: [0u8; 16],
            hBalloonIcon: ptr::null_mut(),
        }
    }
}

pub type WNDENUMPROC = unsafe extern "system" fn(hwnd: HWND, lparam: LPARAM) -> BOOL;

#[link(name = "kernel32")]
extern "system" {
    pub fn LoadLibraryW(lpLibFileName: *const u16) -> HMODULE;
    pub fn GetProcAddress(hModule: HMODULE, lpProcName: *const u8) -> *mut c_void;
    pub fn MultiByteToWideChar(
        CodePage: UINT,
        dwFlags: DWORD,
        lpMultiByteStr: *const u8,
        cbMultiByte: i32,
        lpWideCharStr: *mut u16,
        cchWideChar: i32,
    ) -> i32;
    pub fn MulDiv(nNumber: i32, nNumerator: i32, nDenominator: i32) -> i32;
    pub fn GetCurrentThreadId() -> DWORD;
}

#[link(name = "user32")]
extern "system" {
    pub fn PostMessageW(hwnd: HWND, msg: UINT, wparam: WPARAM, lparam: LPARAM) -> BOOL;
    pub fn GetCapture() -> HWND;
    pub fn SetCapture(hwnd: HWND) -> HWND;
    pub fn ReleaseCapture() -> BOOL;
    pub fn WindowFromPoint(point: POINT) -> HWND;
    pub fn GetWindowThreadProcessId(hwnd: HWND, lpdw_process_id: *mut DWORD) -> DWORD;
    pub fn MoveWindow(hwnd: HWND, x: i32, y: i32, w: i32, h: i32, repaint: BOOL) -> BOOL;
    pub fn SetWindowPos(
        hwnd: HWND,
        hwnd_insert_after: HWND,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        flags: UINT,
    ) -> BOOL;
    pub fn ShowWindow(hwnd: HWND, cmd_show: i32) -> BOOL;
    pub fn EnableWindow(hwnd: HWND, enable: BOOL) -> BOOL;
    pub fn IsWindowVisible(hwnd: HWND) -> BOOL;
    pub fn IsWindowEnabled(hwnd: HWND) -> BOOL;
    pub fn IsIconic(hwnd: HWND) -> BOOL;
    pub fn IsZoomed(hwnd: HWND) -> BOOL;
    pub fn IsChild(hwnd_parent: HWND, hwnd: HWND) -> BOOL;
    pub fn SetParent(hwnd_child: HWND, hwnd_new_parent: HWND) -> HWND;
    pub fn GetAncestor(hwnd: HWND, flags: UINT) -> HWND;
    pub fn GetWindow(hwnd: HWND, cmd: UINT) -> HWND;
    pub fn GetTopWindow(hwnd: HWND) -> HWND;
    pub fn EnumChildWindows(hwnd_parent: HWND, lp_enum_func: WNDENUMPROC, lparam: LPARAM) -> BOOL;
    pub fn GetClassNameW(hwnd: HWND, lp_class_name: *mut u16, max_count: i32) -> i32;
    pub fn GetNextDlgTabItem(hdlg: HWND, hctl: HWND, previous: BOOL) -> HWND;
    pub fn GetWindowRect(hwnd: HWND, rect: *mut RECT) -> BOOL;
    pub fn MapWindowPoints(
        hwnd_from: HWND,
        hwnd_to: HWND,
        lp_points: *mut POINT,
        c_points: UINT,
    ) -> i32;
    pub fn EqualRect(rc1: *const RECT, rc2: *const RECT) -> BOOL;
    pub fn IsRectEmpty(rc: *const RECT) -> BOOL;
    pub fn UnionRect(dst: *mut RECT, rc1: *const RECT, rc2: *const RECT) -> BOOL;
    pub fn AdjustWindowRectEx(rc: *mut RECT, style: DWORD, menu: BOOL, ex_style: DWORD) -> BOOL;
    pub fn GetSystemMetrics(index: i32) -> i32;
    pub fn GetSystemMenu(hwnd: HWND, revert: BOOL) -> HMENU;
    pub fn DeleteMenu(hmenu: HMENU, position: UINT, flags: UINT) -> BOOL;
    pub fn DestroyMenu(hmenu: HMENU) -> BOOL;
    pub fn GetMenu(hwnd: HWND) -> HMENU;
    pub fn GetMenuItemCount(hmenu: HMENU) -> i32;
    pub fn GetSubMenu(hmenu: HMENU, pos: i32) -> HMENU;
    pub fn IsMenu(hmenu: HMENU) -> BOOL;
    pub fn TrackPopupMenu(
        hmenu: HMENU,
        flags: UINT,
        x: i32,
        y: i32,
        reserved: i32,
        hwnd: HWND,
        prc_rect: *const RECT,
    ) -> BOOL;
    pub fn GetCursorPos(pt: *mut POINT) -> BOOL;
    pub fn GetKeyState(vkey: i32) -> i16;
    pub fn SetFocus(hwnd: HWND) -> HWND;
    pub fn GetFocus() -> HWND;
    pub fn SetActiveWindow(hwnd: HWND) -> HWND;
    pub fn SetForegroundWindow(hwnd: HWND) -> BOOL;
    pub fn LockWindowUpdate(hwnd_lock: HWND) -> BOOL;
    pub fn ValidateRect(hwnd: HWND, rect: *const RECT) -> BOOL;
    pub fn UpdateWindow(hwnd: HWND) -> BOOL;
    pub fn RedrawWindow(hwnd: HWND, rect: *const RECT, hrgn: HRGN, flags: UINT) -> BOOL;
    pub fn SetWindowRgn(hwnd: HWND, hrgn: HRGN, redraw: BOOL) -> i32;
    pub fn GetPropW(hwnd: HWND, prop_name: *const u16) -> *mut c_void;
    pub fn SetPropW(hwnd: HWND, prop_name: *const u16, data: *mut c_void) -> BOOL;
    pub fn RemovePropW(hwnd: HWND, prop_name: *const u16) -> *mut c_void;
    pub fn LoadIconW(hinstance: HINSTANCE, icon_name: *const u16) -> HICON;
    pub fn DestroyIcon(hicon: HICON) -> BOOL;
    pub fn CreateIconIndirect(piconinfo: *const ICONINFO) -> HICON;
    pub fn CreateIconFromResourceEx(
        presbits: *mut u8,
        dw_res_size: DWORD,
        f_icon: BOOL,
        dw_ver: DWORD,
        cx_desired: i32,
        cy_desired: i32,
        flags: UINT,
    ) -> HICON;
    pub fn GetDC(hwnd: HWND) -> HDC;
    pub fn ReleaseDC(hwnd: HWND, hdc: HDC) -> i32;
    pub fn WindowFromDC(hdc: HDC) -> HWND;
    pub fn DrawEdge(hdc: HDC, qrc: *mut RECT, edge: UINT, grf_flags: UINT) -> BOOL;
    pub fn FrameRect(hdc: HDC, lprc: *const RECT, hbr: HBRUSH) -> i32;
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
    pub fn CreateCompatibleDC(hdc: HDC) -> HDC;
    pub fn DeleteDC(hdc: HDC) -> BOOL;
    pub fn CreateDIBSection(
        hdc: HDC,
        pbmi: *const BITMAPINFO,
        usage: UINT,
        ppv_bits: *mut *mut c_void,
        h_section: *mut c_void,
        offset: DWORD,
    ) -> HBITMAP;
    pub fn CreateBitmap(
        width: i32,
        height: i32,
        planes: UINT,
        bit_count: UINT,
        bits: *const c_void,
    ) -> HBITMAP;
    pub fn CreateFontIndirectW(lplf: *const LOGFONTW) -> HFONT;
    pub fn GetStockObject(i: i32) -> HGDIOBJ;
    pub fn BitBlt(
        hdc_dest: HDC,
        x: i32,
        y: i32,
        cx: i32,
        cy: i32,
        hdc_src: HDC,
        x1: i32,
        y1: i32,
        rop: DWORD,
    ) -> BOOL;
    pub fn StretchBlt(
        hdc_dest: HDC,
        x_dest: i32,
        y_dest: i32,
        w_dest: i32,
        h_dest: i32,
        hdc_src: HDC,
        x_src: i32,
        y_src: i32,
        w_src: i32,
        h_src: i32,
        rop: DWORD,
    ) -> BOOL;
    pub fn SetStretchBltMode(hdc: HDC, mode: i32) -> i32;
    pub fn CreateRectRgn(x1: i32, y1: i32, x2: i32, y2: i32) -> HRGN;
    pub fn CreateRectRgnIndirect(lprect: *const RECT) -> HRGN;
    pub fn CreateEllipticRgn(x1: i32, y1: i32, x2: i32, y2: i32) -> HRGN;
    pub fn CreateRoundRectRgn(x1: i32, y1: i32, x2: i32, y2: i32, w: i32, h: i32) -> HRGN;
    pub fn CombineRgn(hrgn_dst: HRGN, hrgn_src1: HRGN, hrgn_src2: HRGN, mode: i32) -> i32;
    pub fn FillRgn(hdc: HDC, hrgn: HRGN, hbr: HBRUSH) -> BOOL;
    pub fn ExtCreateRegion(lpx: *const c_void, n_count: DWORD, lp_data: *const u8) -> HRGN;
    pub fn BeginPath(hdc: HDC) -> BOOL;
    pub fn EndPath(hdc: HDC) -> BOOL;
    pub fn MoveToEx(hdc: HDC, x: i32, y: i32, lppt: *mut POINT) -> BOOL;
    pub fn LineTo(hdc: HDC, x: i32, y: i32) -> BOOL;
    pub fn CloseFigure(hdc: HDC) -> BOOL;
    pub fn PathToRegion(hdc: HDC) -> HRGN;
    pub fn SetPixelV(hdc: HDC, x: i32, y: i32, color: COLORREF) -> BOOL;
    pub fn GetClipBox(hdc: HDC, lprect: *mut RECT) -> i32;
    pub fn SaveDC(hdc: HDC) -> i32;
    pub fn RestoreDC(hdc: HDC, n_saved_dc: i32) -> BOOL;
}

#[inline]
pub unsafe fn get_window_long_ptr(hwnd: HWND, index: i32) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        GetWindowLongPtrW(hwnd, index)
    }
    #[cfg(target_pointer_width = "32")]
    {
        GetWindowLongW(hwnd, index) as isize
    }
}

#[inline]
pub unsafe fn set_window_long_ptr(hwnd: HWND, index: i32, val: isize) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        SetWindowLongPtrW(hwnd, index, val)
    }
    #[cfg(target_pointer_width = "32")]
    {
        SetWindowLongW(hwnd, index, val as i32) as isize
    }
}

/// Dynamically invokes `gdi32.dll!GdiAlphaBlend` (zero `msimg32.dll` import).
pub unsafe fn gdi_alpha_blend(
    dst: HDC,
    dx: i32,
    dy: i32,
    dw: i32,
    dh: i32,
    src: HDC,
    sx: i32,
    sy: i32,
    sw: i32,
    sh: i32,
    const_alpha: u8,
) -> bool {
    if dst.is_null() || src.is_null() || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 {
        return false;
    }
    type GdiAlphaBlendFn = unsafe extern "system" fn(
        HDC,
        i32,
        i32,
        i32,
        i32,
        HDC,
        i32,
        i32,
        i32,
        i32,
        BLENDFUNCTION,
    ) -> BOOL;
    static FN_PTR: std::sync::OnceLock<Option<GdiAlphaBlendFn>> = std::sync::OnceLock::new();
    let func = *FN_PTR.get_or_init(|| {
        let name = edk::ui::to_wide_nul("gdi32.dll");
        let hmod = GetModuleHandleW(name.as_ptr());
        if hmod.is_null() {
            return None;
        }
        let p = GetProcAddress(hmod, b"GdiAlphaBlend\0".as_ptr());
        if p.is_null() {
            None
        } else {
            Some(core::mem::transmute::<*mut c_void, GdiAlphaBlendFn>(p))
        }
    });
    let Some(f) = func else {
        return false;
    };
    let bf = BLENDFUNCTION {
        BlendOp: AC_SRC_OVER,
        BlendFlags: 0,
        SourceConstantAlpha: const_alpha,
        AlphaFormat: AC_SRC_ALPHA,
    };
    f(dst, dx, dy, dw, dh, src, sx, sy, sw, sh, bf) != 0
}

/// Dynamically invokes `shell32.dll!Shell_NotifyIconW` (keeps static `.fne` imports minimal).
pub unsafe fn shell_notify_icon(dw_message: DWORD, lp_data: *const NOTIFYICONDATAW) -> bool {
    type ShellNotifyIconFn = unsafe extern "system" fn(DWORD, *const NOTIFYICONDATAW) -> BOOL;
    static FN_PTR: std::sync::OnceLock<Option<ShellNotifyIconFn>> = std::sync::OnceLock::new();
    let func = *FN_PTR.get_or_init(|| {
        let name = edk::ui::to_wide_nul("shell32.dll");
        let mut hmod = GetModuleHandleW(name.as_ptr());
        if hmod.is_null() {
            hmod = LoadLibraryW(name.as_ptr());
        }
        if hmod.is_null() {
            return None;
        }
        let p = GetProcAddress(hmod, b"Shell_NotifyIconW\0".as_ptr());
        if p.is_null() {
            None
        } else {
            Some(core::mem::transmute::<*mut c_void, ShellNotifyIconFn>(p))
        }
    });
    match func {
        Some(f) => f(dw_message, lp_data) != 0,
        None => false,
    }
}
