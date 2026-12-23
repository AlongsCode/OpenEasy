use super::*;

pub const COLOR_BTNFACE: i32 = 15;
pub const COLOR_BTNTEXT: i32 = 18;
pub const COLOR_GRAYTEXT: i32 = 17;
pub const COLOR_WINDOWTEXT: i32 = 8;
pub const COLOR_APPWORKSPACE: i32 = 12;

pub const DFC_BUTTON: u32 = 4;
pub const DFCS_BUTTONPUSH: u32 = 0x0010;
pub const DFCS_INACTIVE: u32 = 0x0100;
pub const DFCS_PUSHED: u32 = 0x0200;

pub const EDGE_SUNKEN: u32 = 0x000A;
pub const EDGE_RAISED: u32 = 0x0005;
pub const BF_RECT: u32 = 0x000F;

pub const DT_LEFT: u32 = 0x0000;
pub const DT_CENTER: u32 = 0x0001;
pub const DT_RIGHT: u32 = 0x0002;
pub const DT_VCENTER: u32 = 0x0004;
pub const DT_WORDBREAK: u32 = 0x0010;
pub const DT_SINGLELINE: u32 = 0x0020;
pub const DT_CALCRECT: u32 = 0x0400;
pub const DT_NOPREFIX: u32 = 0x0800;
pub const DT_END_ELLIPSIS: u32 = 0x8000;

pub const WM_NCCREATE: u32 = 0x0081;
pub const WM_SIZE: u32 = 0x0005;
pub const WM_KILLFOCUS: u32 = 0x0008;
pub const WM_SETCURSOR: u32 = 0x0020;
pub const WM_ERASEBKGND: u32 = 0x0014;
pub const WM_PAINT: u32 = 0x000F;
pub const WM_PRINTCLIENT: u32 = 0x0318;
pub const WM_KEYDOWN: u32 = 0x0100;
pub const WM_CHAR: u32 = 0x0102;
pub const WM_HSCROLL: u32 = 0x0114;
pub const WM_VSCROLL: u32 = 0x0115;
pub const WM_MOUSEMOVE: u32 = 0x0200;
pub const WM_LBUTTONDOWN: u32 = 0x0201;
pub const WM_LBUTTONUP: u32 = 0x0202;
pub const WM_LBUTTONDBLCLK: u32 = 0x0203;
pub const WM_MOUSEWHEEL: u32 = 0x020A;
pub const WM_CAPTURECHANGED: u32 = 0x0215;

pub const MK_LBUTTON: usize = 0x0001;
pub const HTCLIENT: u16 = 1;

pub const VK_TAB: u32 = 0x09;
pub const VK_RETURN: u32 = 0x0D;
pub const VK_CONTROL: i32 = 0x11;
pub const VK_ESCAPE: u32 = 0x1B;
pub const VK_LEFT: u32 = 0x25;
pub const VK_UP: u32 = 0x26;
pub const VK_RIGHT: u32 = 0x27;
pub const VK_DOWN: u32 = 0x28;
pub const VK_DELETE: u32 = 0x2E;
pub const VK_F2: u32 = 0x71;

pub const SB_HORZ: i32 = 0;
pub const SB_VERT: i32 = 1;
pub const SB_LINEUP: u16 = 0;
pub const SB_LINELEFT: u16 = 0;
pub const SB_LINEDOWN: u16 = 1;
pub const SB_LINERIGHT: u16 = 1;
pub const SB_PAGEUP: u16 = 2;
pub const SB_PAGELEFT: u16 = 2;
pub const SB_PAGEDOWN: u16 = 3;
pub const SB_PAGERIGHT: u16 = 3;
pub const SB_THUMBPOSITION: u16 = 4;
pub const SB_THUMBTRACK: u16 = 5;

pub const SIF_RANGE: u32 = 0x0001;
pub const SIF_PAGE: u32 = 0x0002;
pub const SIF_POS: u32 = 0x0004;

pub const LOGPIXELSX: i32 = 88;
pub const LOGPIXELSY: i32 = 90;

pub const PS_SOLID: i32 = 0;
pub const PS_DOT: i32 = 2;

pub const WHITE_BRUSH: i32 = 0;
pub const BLACK_BRUSH: i32 = 4;
pub const NULL_BRUSH: i32 = 5;
pub const DEFAULT_GUI_FONT: i32 = 17;

pub const FW_NORMAL: i32 = 400;
pub const FW_BOLD: i32 = 700;
pub const DEFAULT_CHARSET: u8 = 1;
pub const DEFAULT_QUALITY: u8 = 0;

pub const ES_AUTOHSCROLL: u32 = 0x0080;
pub const ES_PASSWORD: u32 = 0x0020;
pub const EM_SETSEL: u32 = 0x00B1;

pub const CF_UNICODETEXT: u32 = 13;
pub const GA_ROOT: u32 = 2;
pub const CW_USEDEFAULT: i32 = -2147483648;
pub const WS_OVERLAPPEDWINDOW: u32 = 0x00CF_0000;
pub const WS_EX_DLGMODALFRAME: u32 = 0x0000_0001;
pub const WS_EX_CLIENTEDGE: u32 = 0x0000_0200;
pub const HWND_MESSAGE: w32::HWND = (-3isize) as w32::HWND;
pub const GWLP_USERDATA: i32 = -21;

pub const PSD_INHUNDREDTHSOFMILLIMETERS: u32 = 0x0000_0008;
pub const PSD_MARGINS: u32 = 0x0000_0002;
pub const DM_ORIENTATION: u32 = 0x0000_0001;
pub const DM_PAPERSIZE: u32 = 0x0000_0002;
pub const DM_COPIES: u32 = 0x0000_0100;
pub const DMORIENT_LANDSCAPE: i16 = 2;

pub const DMPAPER_LETTER: i16 = 1;
pub const DMPAPER_TABLOID: i16 = 3;
pub const DMPAPER_LEDGER: i16 = 4;
pub const DMPAPER_LEGAL: i16 = 5;
pub const DMPAPER_STATEMENT: i16 = 6;
pub const DMPAPER_EXECUTIVE: i16 = 7;
pub const DMPAPER_A3: i16 = 8;
pub const DMPAPER_A4: i16 = 9;
pub const DMPAPER_A5: i16 = 11;
pub const DMPAPER_B4: i16 = 12;
pub const DMPAPER_B5: i16 = 13;
pub const DMPAPER_FOLIO: i16 = 14;
pub const DMPAPER_NOTE: i16 = 18;

pub const PD_NOSELECTION: u32 = 0x0000_0004;
pub const PD_NOPAGENUMS: u32 = 0x0000_0008;
pub const PD_RETURNDC: u32 = 0x0000_0100;
pub const PD_USEDEVMODECOPIESANDCOLLATE: u32 = 0x0004_0000;

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct SCROLLINFO {
    pub cbSize: u32,
    pub fMask: u32,
    pub nMin: i32,
    pub nMax: i32,
    pub nPage: u32,
    pub nPos: i32,
    pub nTrackPos: i32,
}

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

#[repr(C)]
#[derive(Copy, Clone)]
pub struct DOCINFOW {
    pub cbSize: i32,
    pub lpszDocName: *const u16,
    pub lpszOutput: *const u16,
    pub lpszDatatype: *const u16,
    pub fwType: u32,
}

#[repr(C)]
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
    pub dwExStyle: u32,
}

#[repr(C)]
pub struct MSG {
    pub hwnd: w32::HWND,
    pub message: u32,
    pub wParam: usize,
    pub lParam: isize,
    pub time: u32,
    pub pt: w32::POINT,
}

#[repr(C)]
pub struct PAGESETUPDLGW {
    pub lStructSize: u32,
    pub hwndOwner: w32::HWND,
    pub hDevMode: Handle,
    pub hDevNames: Handle,
    pub Flags: u32,
    pub ptPaperSize: w32::POINT,
    pub rtMinMargin: w32::RECT,
    pub rtMargin: w32::RECT,
    pub hInstance: w32::HINSTANCE,
    pub lCustData: isize,
    pub lpfnPageSetupHook: *mut c_void,
    pub lpfnPagePaintHook: *mut c_void,
    pub lpPageSetupTemplateName: *const u16,
    pub hPageSetupTemplate: Handle,
}

#[repr(C)]
pub struct DEVMODEW_PREFIX {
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
}

// PRINTDLGW uses `#pragma pack(push, 1)` on x86 Win32 (`commdlg.h`), default alignment on x64!
#[cfg(target_pointer_width = "32")]
#[repr(C, packed(1))]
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
    pub lpfnPrintHook: *mut c_void,
    pub lpfnSetupHook: *mut c_void,
    pub lpPrintTemplateName: *const u16,
    pub lpSetupTemplateName: *const u16,
    pub hPrintTemplate: Handle,
    pub hSetupTemplate: Handle,
}

#[cfg(target_pointer_width = "64")]
#[repr(C)]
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
    pub lpfnPrintHook: *mut c_void,
    pub lpfnSetupHook: *mut c_void,
    pub lpPrintTemplateName: *const u16,
    pub lpSetupTemplateName: *const u16,
    pub hPrintTemplate: Handle,
    pub hSetupTemplate: Handle,
}

pub type SUBCLASSPROC = unsafe extern "system" fn(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
    uid_subclass: usize,
    ref_data: usize,
) -> isize;

#[link(name = "user32")]
#[allow(clashing_extern_declarations)]
extern "system" {
    pub fn GetSysColor(nIndex: i32) -> u32;
    pub fn GetSysColorBrush(nIndex: i32) -> w32::HBRUSH;
    pub fn DrawFrameControl(hdc: w32::HDC, lprc: *mut w32::RECT, uType: u32, uState: u32) -> w32::BOOL;
    pub fn DrawTextW(
        hdc: w32::HDC,
        lpchText: *const u16,
        cchText: i32,
        lprc: *mut w32::RECT,
        format: u32,
    ) -> i32;
    pub fn OffsetRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
    pub fn InflateRect(lprc: *mut w32::RECT, dx: i32, dy: i32) -> w32::BOOL;
    pub fn PtInRect(lprc: *const w32::RECT, pt: w32::POINT) -> w32::BOOL;
    pub fn InvertRect(hdc: w32::HDC, lprc: *const w32::RECT) -> w32::BOOL;
    pub fn SetCapture(hwnd: w32::HWND) -> w32::HWND;
    pub fn GetCapture() -> w32::HWND;
    pub fn ReleaseCapture() -> w32::BOOL;
    pub fn SetScrollInfo(hwnd: w32::HWND, nBar: i32, lpsi: *const SCROLLINFO, redraw: w32::BOOL) -> i32;
    pub fn ScreenToClient(hwnd: w32::HWND, lpPoint: *mut w32::POINT) -> w32::BOOL;
    pub fn SetCursor(hCursor: Handle) -> Handle;
    pub fn LoadCursorW(hInstance: w32::HINSTANCE, lpCursorName: *const u16) -> Handle;
    pub fn LoadBitmapW(hInstance: w32::HINSTANCE, lpBitmapName: *const u16) -> w32::HBITMAP;
    pub fn GetActiveWindow() -> w32::HWND;
    pub fn GetWindowTextLengthW(hwnd: w32::HWND) -> i32;
    pub fn GetWindowTextW(hwnd: w32::HWND, lpString: *mut u16, nMaxCount: i32) -> i32;
    pub fn SetWindowTextW(hwnd: w32::HWND, lpString: *const u16) -> w32::BOOL;
    pub fn GetMessageW(lpMsg: *mut MSG, hWnd: w32::HWND, wMsgFilterMin: u32, wMsgFilterMax: u32) -> w32::BOOL;
    pub fn TranslateMessage(lpMsg: *const MSG) -> w32::BOOL;
    pub fn DispatchMessageW(lpMsg: *const MSG) -> isize;
    pub fn OpenClipboard(hWndNewOwner: w32::HWND) -> w32::BOOL;
    pub fn CloseClipboard() -> w32::BOOL;
    pub fn EmptyClipboard() -> w32::BOOL;
    pub fn SetClipboardData(uFormat: u32, hMem: Handle) -> Handle;
    pub fn GetClipboardData(uFormat: u32) -> Handle;
    pub fn IsClipboardFormatAvailable(format: u32) -> w32::BOOL;
    pub fn RegisterClipboardFormatW(lpszFormat: *const u16) -> u32;
}

#[link(name = "gdi32")]
extern "system" {
    pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    pub fn CreatePen(iStyle: i32, cWidth: i32, color: u32) -> Handle;
    pub fn Rectangle(hdc: w32::HDC, left: i32, top: i32, right: i32, bottom: i32) -> w32::BOOL;
    pub fn GetDeviceCaps(hdc: w32::HDC, index: i32) -> i32;
    pub fn GetObjectW(h: Handle, c: i32, pv: *mut c_void) -> i32;
    pub fn IntersectClipRect(hdc: w32::HDC, left: i32, top: i32, right: i32, bottom: i32) -> i32;
    pub fn SetViewportOrgEx(hdc: w32::HDC, x: i32, y: i32, lppt: *mut w32::POINT) -> w32::BOOL;
    pub fn StartDocW(hdc: w32::HDC, lpdi: *const DOCINFOW) -> i32;
    pub fn EndDoc(hdc: w32::HDC) -> i32;
    pub fn StartPage(hdc: w32::HDC) -> i32;
    pub fn EndPage(hdc: w32::HDC) -> i32;
}

#[link(name = "comctl32")]
extern "system" {
    pub fn SetWindowSubclass(
        hwnd: w32::HWND,
        pfnSubclass: SUBCLASSPROC,
        uIdSubclass: usize,
        dwRefData: usize,
    ) -> w32::BOOL;
    pub fn RemoveWindowSubclass(
        hwnd: w32::HWND,
        pfnSubclass: SUBCLASSPROC,
        uIdSubclass: usize,
    ) -> w32::BOOL;
    pub fn DefSubclassProc(hwnd: w32::HWND, msg: u32, wparam: usize, lparam: isize) -> isize;
}

fn load_comdlg32() -> w32::HMODULE {
    static MOD: OnceLock<usize> = OnceLock::new();
    *MOD.get_or_init(|| {
        let name = edk::ui::to_wide_nul("comdlg32.dll");
        unsafe { w32::LoadLibraryW(name.as_ptr()) as usize }
    }) as w32::HMODULE
}

pub unsafe fn call_page_setup_dlg_w(psd: *mut PAGESETUPDLGW) -> w32::BOOL {
    type FnType = unsafe extern "system" fn(*mut PAGESETUPDLGW) -> w32::BOOL;
    let hmod = load_comdlg32();
    if hmod.is_null() {
        return 0;
    }
    let proc = w32::GetProcAddress(hmod, b"PageSetupDlgW\0".as_ptr());
    if proc.is_null() {
        return 0;
    }
    let f: FnType = transmute(proc);
    f(psd)
}

pub unsafe fn call_print_dlg_w(pd: *mut PRINTDLGW) -> w32::BOOL {
    type FnType = unsafe extern "system" fn(*mut PRINTDLGW) -> w32::BOOL;
    let hmod = load_comdlg32();
    if hmod.is_null() {
        return 0;
    }
    let proc = w32::GetProcAddress(hmod, b"PrintDlgW\0".as_ptr());
    if proc.is_null() {
        return 0;
    }
    let f: FnType = transmute(proc);
    f(pd)
}

#[inline]
pub fn loword_i16(lp: isize) -> i32 {
    ((lp as usize) & 0xFFFF) as u16 as i16 as i32
}

#[inline]
pub fn hiword_i16(lp: isize) -> i32 {
    (((lp as usize) >> 16) & 0xFFFF) as u16 as i16 as i32
}

#[inline]
pub fn loword_u16(wp: usize) -> u16 {
    (wp & 0xFFFF) as u16
}

#[inline]
pub fn hiword_u16(wp: usize) -> u16 {
    ((wp >> 16) & 0xFFFF) as u16
}

#[inline]
pub unsafe fn get_user_ptr(hwnd: w32::HWND) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        w32::GetWindowLongPtrW(hwnd, GWLP_USERDATA)
    }
    #[cfg(target_pointer_width = "32")]
    {
        w32::GetWindowLongW(hwnd, GWLP_USERDATA) as isize
    }
}

#[inline]
pub unsafe fn set_user_ptr(hwnd: w32::HWND, val: isize) -> isize {
    #[cfg(target_pointer_width = "64")]
    {
        w32::SetWindowLongPtrW(hwnd, GWLP_USERDATA, val)
    }
    #[cfg(target_pointer_width = "32")]
    {
        w32::SetWindowLongW(hwnd, GWLP_USERDATA, val as i32) as isize
    }
}
