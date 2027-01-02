//! Win32 GDI & User32 constants, structs, and FFI declarations shared by 2D drawing units.

use core::ffi::c_void;
use core::ptr;

use crate::runtime::ui_common::w32;

pub const MM_TEXT: i32 = 1;
pub const MM_ANISOTROPIC: i32 = 8;

pub const PS_SOLID: i32 = 0;
pub const PS_DASH: i32 = 1;
pub const PS_DOT: i32 = 2;
pub const PS_DASHDOT: i32 = 3;
pub const PS_DASHDOTDOT: i32 = 4;
pub const PS_NULL: i32 = 5;
pub const PS_INSIDEFRAME: i32 = 6;

pub const BS_NULL: u32 = 1;

pub const HS_HORIZONTAL: i32 = 0;
pub const HS_VERTICAL: i32 = 1;
pub const HS_FDIAGONAL: i32 = 2;
pub const HS_BDIAGONAL: i32 = 3;
pub const HS_CROSS: i32 = 4;
pub const HS_DIAGCROSS: i32 = 5;

pub const WHITE_BRUSH: i32 = 0;
pub const BLACK_PEN: i32 = 7;

pub const OBJ_BRUSH: u32 = 2;
pub const OBJ_BITMAP: u32 = 7;

pub const WINDING: i32 = 2;

pub const NOTSRCCOPY: u32 = 0x0033_0008;
pub const SRCINVERT: u32 = 0x0066_0046;
pub const SRCPAINT: u32 = 0x00EE_0086;
pub const SRCAND: u32 = 0x0088_00C6;

pub const HORZRES: i32 = 8;
pub const VERTRES: i32 = 10;
pub const LOGPIXELSX: i32 = 88;
pub const LOGPIXELSY: i32 = 90;

pub const DI_NORMAL: u32 = 0x0003;
pub const ERROR: i32 = 0;

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct LOGBRUSH {
    pub lbStyle: u32,
    pub lbColor: u32,
    pub lbHatch: usize,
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

impl Default for BITMAP {
    fn default() -> Self {
        Self {
            bmType: 0,
            bmWidth: 0,
            bmHeight: 0,
            bmWidthBytes: 0,
            bmPlanes: 0,
            bmBitsPixel: 0,
            bmBits: ptr::null_mut(),
        }
    }
}

#[repr(C)]
#[derive(Copy, Clone, Default)]
pub struct TEXTMETRICW {
    pub tmHeight: i32,
    pub tmAscent: i32,
    pub tmDescent: i32,
    pub tmInternalLeading: i32,
    pub tmExternalLeading: i32,
    pub tmAveCharWidth: i32,
    pub tmMaxCharWidth: i32,
    pub tmWeight: i32,
    pub tmOverhang: i32,
    pub tmDigitizedAspectX: i32,
    pub tmDigitizedAspectY: i32,
    pub tmFirstChar: u16,
    pub tmLastChar: u16,
    pub tmDefaultChar: u16,
    pub tmBreakChar: u16,
    pub tmItalic: u8,
    pub tmUnderlined: u8,
    pub tmStruckOut: u8,
    pub tmPitchAndFamily: u8,
    pub tmCharSet: u8,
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

#[link(name = "user32")]
extern "system" {
    pub fn IntersectRect(
        lprc_dst: *mut w32::RECT,
        lprc_src1: *const w32::RECT,
        lprc_src2: *const w32::RECT,
    ) -> w32::BOOL;
    pub fn InvertRect(hdc: w32::HDC, lprc: *const w32::RECT) -> w32::BOOL;
    pub fn ScrollDC(
        hdc: w32::HDC,
        dx: i32,
        dy: i32,
        lprc_scroll: *const w32::RECT,
        lprc_clip: *const w32::RECT,
        hrgn_update: w32::HRGN,
        lprc_update: *mut w32::RECT,
    ) -> w32::BOOL;
    pub fn GetIconInfo(hicon: w32::HICON, piconinfo: *mut w32::ICONINFO) -> w32::BOOL;
    pub fn DrawIconEx(
        hdc: w32::HDC,
        x_left: i32,
        y_top: i32,
        hicon: w32::HICON,
        cx_width: i32,
        cy_width: i32,
        istep_if_ani_cur: u32,
        hbr_flicker_free_draw: w32::HBRUSH,
        di_flags: u32,
    ) -> w32::BOOL;
    pub fn LoadBitmapW(hinst: w32::HINSTANCE, name: *const u16) -> w32::HBITMAP;
}

#[link(name = "gdi32")]
extern "system" {
    pub fn SetMapMode(hdc: w32::HDC, mode: i32) -> i32;
    pub fn GetWindowExtEx(hdc: w32::HDC, lpsize: *mut w32::SIZE) -> w32::BOOL;
    pub fn SetWindowExtEx(
        hdc: w32::HDC,
        x: i32,
        y: i32,
        lpsz: *mut w32::SIZE,
    ) -> w32::BOOL;
    pub fn GetViewportOrgEx(hdc: w32::HDC, lppoint: *mut w32::POINT) -> w32::BOOL;
    pub fn SetViewportOrgEx(
        hdc: w32::HDC,
        x: i32,
        y: i32,
        lppt: *mut w32::POINT,
    ) -> w32::BOOL;
    pub fn GetWindowOrgEx(hdc: w32::HDC, lppoint: *mut w32::POINT) -> w32::BOOL;
    pub fn SetWindowOrgEx(
        hdc: w32::HDC,
        x: i32,
        y: i32,
        lppt: *mut w32::POINT,
    ) -> w32::BOOL;
    pub fn IntersectClipRect(
        hdc: w32::HDC,
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
    ) -> i32;
    pub fn CreateCompatibleBitmap(hdc: w32::HDC, cx: i32, cy: i32) -> w32::HBITMAP;
    pub fn CreateBrushIndirect(plbrush: *const LOGBRUSH) -> w32::HBRUSH;
    pub fn CreateHatchBrush(i_hatch: i32, color: u32) -> w32::HBRUSH;
    pub fn CreatePatternBrush(hbm: w32::HBITMAP) -> w32::HBRUSH;
    pub fn GetObjectW(h: w32::HGDIOBJ, c: i32, pv: *mut c_void) -> i32;
    pub fn GetObjectType(h: w32::HGDIOBJ) -> u32;
    pub fn GetCurrentObject(hdc: w32::HDC, obj_type: u32) -> w32::HGDIOBJ;
    pub fn GetDeviceCaps(hdc: w32::HDC, index: i32) -> i32;
    pub fn SetROP2(hdc: w32::HDC, rop2: i32) -> i32;
    pub fn SetPolyFillMode(hdc: w32::HDC, mode: i32) -> i32;
    pub fn SetBrushOrgEx(
        hdc: w32::HDC,
        x: i32,
        y: i32,
        lppt: *mut w32::POINT,
    ) -> w32::BOOL;
    pub fn GdiFlush() -> w32::BOOL;
    pub fn DPtoLP(hdc: w32::HDC, lppt: *mut w32::POINT, c: i32) -> w32::BOOL;
    pub fn LPtoDP(hdc: w32::HDC, lppt: *mut w32::POINT, c: i32) -> w32::BOOL;
    pub fn GetPixel(hdc: w32::HDC, x: i32, y: i32) -> u32;
    pub fn Ellipse(
        hdc: w32::HDC,
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
    ) -> w32::BOOL;
    pub fn Arc(
        hdc: w32::HDC,
        x1: i32,
        y1: i32,
        x2: i32,
        y2: i32,
        x3: i32,
        y3: i32,
        x4: i32,
        y4: i32,
    ) -> w32::BOOL;
    pub fn Chord(
        hdc: w32::HDC,
        x1: i32,
        y1: i32,
        x2: i32,
        y2: i32,
        x3: i32,
        y3: i32,
        x4: i32,
        y4: i32,
    ) -> w32::BOOL;
    pub fn Pie(
        hdc: w32::HDC,
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
        xr1: i32,
        yr1: i32,
        xr2: i32,
        yr2: i32,
    ) -> w32::BOOL;
    pub fn Rectangle(
        hdc: w32::HDC,
        left: i32,
        top: i32,
        right: i32,
        bottom: i32,
    ) -> w32::BOOL;
    pub fn Polygon(hdc: w32::HDC, apt: *const w32::POINT, cpt: i32) -> w32::BOOL;
    pub fn GetTextMetricsW(hdc: w32::HDC, lptm: *mut TEXTMETRICW) -> w32::BOOL;
    pub fn GetTextExtentPoint32W(
        hdc: w32::HDC,
        lp_string: *const u16,
        c: i32,
        psizl: *mut w32::SIZE,
    ) -> w32::BOOL;
    pub fn TextOutW(
        hdc: w32::HDC,
        x: i32,
        y: i32,
        lp_string: *const u16,
        c: i32,
    ) -> w32::BOOL;
    pub fn CreateDCW(
        pwsz_driver: *const u16,
        pwsz_device: *const u16,
        psz_port: *const u16,
        pdm: *const c_void,
    ) -> w32::HDC;
    pub fn StartDocW(hdc: w32::HDC, lpdi: *const DOCINFOW) -> i32;
    pub fn EndDoc(hdc: w32::HDC) -> i32;
    pub fn AbortDoc(hdc: w32::HDC) -> i32;
    pub fn StartPage(hdc: w32::HDC) -> i32;
    pub fn EndPage(hdc: w32::HDC) -> i32;
}
