//! Coordinate mapping, GDI pens/brushes/fonts, ROP mapping, and printable argument formatting.

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::*;

use crate::runtime::datetime;
use crate::runtime::ui_common::{decode_utf8_or_gbk, w32, ScopedHBitmap};
use crate::runtime::value;

use super::gdi;

#[inline]
pub(crate) fn normalize_rect(l: i32, t: i32, r: i32, b: i32) -> w32::RECT {
    w32::RECT {
        left: l.min(r),
        top: t.min(b),
        right: l.max(r),
        bottom: t.max(b),
    }
}

pub(crate) fn format_printable_arg(arg: &MDataInf) -> Option<String> {
    let slot = value::copy_slot(arg);
    let dt = slot.dt_data_type;
    let v = slot.value;
    unsafe {
        match dt {
            SDT_NULL => Some(String::new()),
            SDT_TEXT => {
                if v.text_ptr.is_null() {
                    Some(String::new())
                } else {
                    Some(decode_utf8_or_gbk(
                        CStr::from_ptr(v.text_ptr as *const c_char).to_bytes(),
                    ))
                }
            }
            SDT_BOOL => Some(if v.bool_val != 0 {
                "真".to_owned()
            } else {
                "假".to_owned()
            }),
            SDT_DATE_TIME => Some(datetime::format_datetime_utf8(v.date_val, 1)),
            SDT_BYTE => Some(format!("{}", v.byte_val)),
            SDT_SHORT => Some(format!("{}", v.short_val)),
            SDT_UINT16 => Some(format!("{}", v.uint16_val)),
            SDT_INT => Some(format!("{}", v.int_val)),
            SDT_UINT32 => Some(format!("{}", v.uint_val)),
            SDT_INT64 => Some(format!("{}", v.int64_val)),
            SDT_UINT64 => Some(format!("{}", v.uint64_val)),
            SDT_INT_PTR => Some(format!("{}", v.intptr_val)),
            SDT_PTR => Some(format!("{}", v.uintptr_val)),
            SDT_FLOAT => Some(format_float_compact(v.float_val as f64, 7)),
            SDT_DOUBLE => Some(format_float_compact(v.double_val, 15)),
            _ => None,
        }
    }
}

fn format_float_compact(val: f64, sig: usize) -> String {
    if !val.is_finite() {
        return format!("{val}");
    }
    if val == 0.0 {
        return "0".to_owned();
    }
    let s = format!("{val:.*}", sig);
    if let Some(dot) = s.find('.') {
        let trimmed = s.trim_end_matches('0');
        if trimmed.len() == dot + 1 {
            trimmed[..dot].to_owned()
        } else {
            trimmed.to_owned()
        }
    } else {
        s
    }
}

pub(crate) unsafe fn set_draw_unit(hdc: Handle, mut unit: i32) {
    if hdc.is_null() {
        return;
    }
    if !(0..=5).contains(&unit) {
        unit = 0;
    }
    gdi::SetMapMode(hdc, unit + 1);
    if unit == 0 {
        return;
    }
    gdi::SetMapMode(hdc, gdi::MM_ANISOTROPIC);
    let mut ext = w32::SIZE::default();
    if gdi::GetWindowExtEx(hdc, &mut ext) != 0 {
        gdi::SetWindowExtEx(hdc, ext.cx, -ext.cy, ptr::null_mut());
    }
    let mut pt = w32::POINT::default();
    if gdi::GetViewportOrgEx(hdc, &mut pt) != 0 && (pt.x != 0 || pt.y != 0) {
        gdi::SetViewportOrgEx(hdc, 0, 0, ptr::null_mut());
    }
    if gdi::GetWindowOrgEx(hdc, &mut pt) != 0 && (pt.x != 0 || pt.y != 0) {
        gdi::SetWindowOrgEx(hdc, 0, 0, ptr::null_mut());
    }
}

pub(crate) unsafe fn create_draw_pen(pen_style: i32, pen_width: i32, pen_color: u32) -> Handle {
    const STYLES: [i32; 7] = [
        gdi::PS_NULL,
        gdi::PS_SOLID,
        gdi::PS_DASH,
        gdi::PS_DOT,
        gdi::PS_DASHDOT,
        gdi::PS_DASHDOTDOT,
        gdi::PS_INSIDEFRAME,
    ];
    let ps = if (0..7).contains(&pen_style) {
        STYLES[pen_style as usize]
    } else {
        gdi::PS_SOLID
    };
    let w = if pen_style == 0 { 0 } else { pen_width.max(0) };
    w32::CreatePen(ps, w, pen_color & 0x00FF_FFFF)
}

// Exact 48 monochrome 8x8 brush bitmaps from original krnln `s_wBrhBmpData`.
static BRUSH_PATTERNS: [[u16; 8]; 48] = [
    [0xFF, 0xFF, 0xFF, 0xDF, 0xFF, 0xFF, 0xFF, 0xFD],
    [0xEF, 0xFF, 0xFE, 0xFF, 0xEF, 0xFF, 0xFE, 0xFF],
    [0xBB, 0xFF, 0xEE, 0xFF, 0xBB, 0xFF, 0xEE, 0xFF],
    [0xEE, 0xBB, 0xEE, 0xBB, 0xEE, 0xBB, 0xEE, 0xBB],
    [0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD],
    [0xAA, 0x55, 0xAA, 0x75, 0xAA, 0x55, 0xAA, 0x57],
    [0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA],
    [0x44, 0xAA, 0x11, 0xAA, 0x44, 0xAA, 0x11, 0xAA],
    [0x44, 0x11, 0x44, 0x11, 0x44, 0x11, 0x44, 0x11],
    [0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00],
    [0x00, 0x40, 0x00, 0x04, 0x00, 0x40, 0x00, 0x04],
    [0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x08],
    [0xEE, 0xDD, 0xBB, 0x77, 0xEE, 0xDD, 0xBB, 0x77],
    [0xDD, 0xEE, 0x77, 0xBB, 0xDD, 0xEE, 0x77, 0xBB],
    [0xCC, 0x99, 0x33, 0x66, 0xCC, 0x99, 0x33, 0x66],
    [0xCC, 0x66, 0x33, 0x99, 0xCC, 0x66, 0x33, 0x99],
    [0x7C, 0xF8, 0xF1, 0xE3, 0xC7, 0x8F, 0x1F, 0x3E],
    [0x8F, 0xC7, 0xE3, 0xF1, 0xF8, 0x7C, 0x3E, 0x1F],
    [0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD],
    [0x00, 0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF],
    [0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA],
    [0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0xFF],
    [0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99],
    [0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF],
    [0xBB, 0x77, 0xFF, 0xFF, 0xFF, 0xFF, 0xEE, 0xDD],
    [0xFF, 0xFF, 0xFF, 0xFF, 0x77, 0xBB, 0xDD, 0xEE],
    [0xFF, 0xFF, 0xF0, 0xFF, 0xFF, 0xFF, 0x0F, 0xFF],
    [0x7F, 0x7F, 0x7F, 0x7F, 0xF7, 0xF7, 0xF7, 0xF7],
    [0xDF, 0xFB, 0x7F, 0xF7, 0xBF, 0xFD, 0xEF, 0xFE],
    [0x27, 0x3F, 0xF3, 0x72, 0x4E, 0xCF, 0xFC, 0xE4],
    [0x7B, 0xFC, 0xCF, 0xB7, 0x7B, 0xFC, 0xCF, 0xB7],
    [0xFF, 0xFC, 0x5B, 0xE7, 0xFF, 0xFC, 0x5B, 0xE7],
    [0x7F, 0xFE, 0xFC, 0x7B, 0xB7, 0xCF, 0xDF, 0xBF],
    [0x00, 0xEF, 0xEF, 0xEF, 0x00, 0xFE, 0xFE, 0xFE],
    [0xBB, 0xD5, 0xEE, 0x75, 0xBB, 0x57, 0xEE, 0x7D],
    [0xE1, 0xE1, 0xE1, 0xE1, 0xAA, 0x55, 0xAA, 0x55],
    [0xFB, 0xFD, 0xFF, 0xBF, 0xDF, 0xBF, 0xFF, 0xFD],
    [0xFD, 0xFF, 0xFD, 0xFF, 0x55, 0xFF, 0xFD, 0xFF],
    [0x77, 0xFF, 0xDF, 0xFF, 0x77, 0xFF, 0xFD, 0xFF],
    [0xF3, 0xED, 0xDE, 0x3F, 0xCF, 0xF7, 0xFB, 0xFB],
    [0x00, 0x99, 0x00, 0x66, 0x00, 0x99, 0x00, 0x66],
    [0x22, 0x9D, 0x3C, 0x3C, 0x22, 0xD9, 0xC1, 0xC1],
    [0xBB, 0xBB, 0x00, 0xBB, 0xBB, 0xBB, 0x00, 0xBB],
    [0xBF, 0xBF, 0xBF, 0xBF, 0x00, 0xBF, 0xBF, 0xBF],
    [0xCC, 0x33, 0x33, 0xCC, 0xCC, 0x33, 0x33, 0xCC],
    [0x87, 0x87, 0x87, 0x87, 0x78, 0x78, 0x78, 0x78],
    [0xBE, 0x7F, 0xBE, 0xDD, 0xEB, 0xF7, 0xEB, 0xDD],
    [0xC1, 0xE3, 0xF7, 0xFF, 0xF7, 0xE3, 0xC1, 0x80],
];

pub(crate) unsafe fn create_draw_brush(brush_style: i32, brush_color: u32) -> Handle {
    let clr = brush_color & 0x00FF_FFFF;
    if brush_style == 0 {
        let lb = gdi::LOGBRUSH {
            lbStyle: gdi::BS_NULL,
            lbColor: 0,
            lbHatch: 0,
        };
        return gdi::CreateBrushIndirect(&lb);
    }
    if brush_style == 1 {
        return w32::CreateSolidBrush(clr);
    }
    if (2..=7).contains(&brush_style) {
        const HATCHES: [i32; 6] = [
            gdi::HS_BDIAGONAL,
            gdi::HS_CROSS,
            gdi::HS_DIAGCROSS,
            gdi::HS_FDIAGONAL,
            gdi::HS_HORIZONTAL,
            gdi::HS_VERTICAL,
        ];
        return gdi::CreateHatchBrush(HATCHES[(brush_style - 2) as usize], clr);
    }
    if (8..=55).contains(&brush_style) {
        let pat = ScopedHBitmap::new(w32::CreateBitmap(
            8,
            8,
            1,
            1,
            BRUSH_PATTERNS[(brush_style - 8) as usize].as_ptr() as *const c_void,
        ));
        if pat.is_valid() {
            return gdi::CreatePatternBrush(pat.get());
        }
    }
    w32::CreateSolidBrush(clr)
}

pub(crate) unsafe fn create_scaled_draw_font(
    font_bytes: &[u8],
    unit: i32,
    target_dc: Handle,
    is_printer: bool,
) -> Handle {
    let mut lfw: w32::LOGFONTW = core::mem::zeroed();
    if font_bytes.len() == size_of::<w32::LOGFONTA>() {
        let lfa: w32::LOGFONTA = ptr::read_unaligned(font_bytes.as_ptr() as *const w32::LOGFONTA);
        lfw.lfHeight = lfa.lfHeight;
        lfw.lfWidth = lfa.lfWidth;
        lfw.lfEscapement = lfa.lfEscapement;
        lfw.lfOrientation = lfa.lfOrientation;
        lfw.lfWeight = lfa.lfWeight;
        lfw.lfItalic = lfa.lfItalic;
        lfw.lfUnderline = lfa.lfUnderline;
        lfw.lfStrikeOut = lfa.lfStrikeOut;
        lfw.lfCharSet = w32::DEFAULT_CHARSET;
        lfw.lfOutPrecision = w32::OUT_DEFAULT_PRECIS;
        lfw.lfClipPrecision = w32::CLIP_DEFAULT_PRECIS;
        lfw.lfQuality = w32::PROOF_QUALITY;
        lfw.lfPitchAndFamily = w32::DEFAULT_PITCH;
        let face_len = lfa.lfFaceName.iter().position(|&b| b == 0).unwrap_or(32);
        let face = decode_utf8_or_gbk(&lfa.lfFaceName[..face_len]);
        let wface: Vec<u16> = face.encode_utf16().collect();
        let n = wface.len().min(31);
        lfw.lfFaceName[..n].copy_from_slice(&wface[..n]);
        lfw.lfFaceName[n] = 0;
    } else {
        let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
        if gdi::GetObjectW(
            def_font,
            size_of::<w32::LOGFONTW>() as i32,
            (&mut lfw as *mut w32::LOGFONTW) as *mut c_void,
        ) == 0
        {
            return ptr::null_mut();
        }
    }

    let mut screen_dpi = 96i32;
    let scr = w32::GetDC(ptr::null_mut());
    if !scr.is_null() {
        let d = gdi::GetDeviceCaps(scr, gdi::LOGPIXELSY);
        if d > 0 {
            screen_dpi = d;
        }
        w32::ReleaseDC(ptr::null_mut(), scr);
    }

    let abs_h = (lfw.lfHeight as f64).abs();
    const UNITS_PER_INCH: [f64; 5] = [254.0, 2540.0, 100.0, 1000.0, 1440.0];

    if is_printer {
        let pts72 = abs_h * 72.0 / (screen_dpi as f64);
        if unit == 0 {
            let prt_dpi = if !target_dc.is_null() {
                gdi::GetDeviceCaps(target_dc, gdi::LOGPIXELSY)
            } else {
                screen_dpi
            };
            if prt_dpi > 0 {
                lfw.lfHeight = -((pts72 * (prt_dpi as f64) / 72.0).round() as i32);
            }
        } else if (1..=5).contains(&unit) {
            lfw.lfHeight = -(((abs_h / (screen_dpi as f64)) * UNITS_PER_INCH[(unit - 1) as usize])
                .round() as i32);
        }
    } else if (1..=5).contains(&unit) {
        lfw.lfHeight = -(((abs_h / (screen_dpi as f64)) * UNITS_PER_INCH[(unit - 1) as usize])
            .round() as i32);
    }
    w32::CreateFontIndirectW(&lfw)
}

#[inline]
pub(crate) fn map_draw_rop(mode: i32) -> u32 {
    match mode {
        1 => w32::SRCCOPY,
        2 => gdi::NOTSRCCOPY,
        3 => gdi::SRCINVERT,
        4 => gdi::SRCPAINT,
        5 => gdi::SRCAND,
        _ => mode as u32,
    }
}
