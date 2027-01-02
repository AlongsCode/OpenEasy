//! Surface capture to 24-bit BMP and non-visual design-mode icon painting.

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::abi::Handle;

use crate::runtime::image::{self, ImageRgba};
use crate::runtime::ui_common::{w32, ScopedHBitmap, ScopedHDC};

use super::gdi;

pub(crate) unsafe fn capture_hdc_to_bmp24(
    src_dc: Handle,
    src_w: i32,
    src_h: i32,
    req_w: i32,
    req_h: i32,
) -> Vec<u8> {
    if src_dc.is_null() || src_w <= 0 || src_h <= 0 {
        return Vec::new();
    }
    let out_w = if req_w < 0 {
        w32::MulDiv(src_w, (-req_w).max(10), 100)
    } else if req_w > 0 {
        req_w
    } else {
        src_w
    };
    let out_h = if req_h < 0 {
        w32::MulDiv(src_h, (-req_h).max(10), 100)
    } else if req_h > 0 {
        req_h
    } else {
        src_h
    };
    if out_w <= 0 || out_h <= 0 {
        return Vec::new();
    }

    let bmi = w32::BITMAPINFO {
        bmiHeader: w32::BITMAPINFOHEADER {
            biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
            biWidth: out_w,
            biHeight: -out_h,
            biPlanes: 1,
            biBitCount: 32,
            biCompression: w32::BI_RGB,
            ..Default::default()
        },
        bmiColors: [w32::RGBQUAD::default()],
    };
    let mut bits: *mut c_void = ptr::null_mut();
    let dib = ScopedHBitmap::new(w32::CreateDIBSection(
        src_dc,
        &bmi,
        w32::DIB_RGB_COLORS,
        &mut bits,
        ptr::null_mut(),
        0,
    ));
    let mem_dc = ScopedHDC::new(w32::CreateCompatibleDC(src_dc));
    if !dib.is_valid() || bits.is_null() || !mem_dc.is_valid() {
        return Vec::new();
    }
    let old = w32::SelectObject(mem_dc.get(), dib.get());
    w32::SetStretchBltMode(mem_dc.get(), w32::HALFTONE);
    gdi::SetBrushOrgEx(mem_dc.get(), 0, 0, ptr::null_mut());
    if out_w == src_w && out_h == src_h {
        w32::BitBlt(mem_dc.get(), 0, 0, out_w, out_h, src_dc, 0, 0, w32::SRCCOPY);
    } else {
        w32::StretchBlt(
            mem_dc.get(),
            0,
            0,
            out_w,
            out_h,
            src_dc,
            0,
            0,
            src_w,
            src_h,
            w32::SRCCOPY,
        );
    }
    gdi::GdiFlush();
    w32::SelectObject(mem_dc.get(), old);

    let px_count = (out_w as usize) * (out_h as usize);
    let bgra = core::slice::from_raw_parts(bits as *const u8, px_count * 4);
    let mut rgba = vec![0u8; px_count * 4];
    for (src, dst) in bgra.chunks_exact(4).zip(rgba.chunks_exact_mut(4)) {
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = 255;
    }
    let img = ImageRgba {
        rgba,
        width: out_w as u32,
        height: out_h as u32,
        format: image::ImageFormat::Bmp,
        has_alpha: false,
        hotspot_x: 0,
        hotspot_y: 0,
    };
    image::encode_bmp24(&img, 255, 255, 255)
}

/// Paints a 24×24 non-visual function-provider icon in design mode (e.g. `打印机` bmp 1035).
pub(crate) unsafe fn paint_non_visual_design_icon(hwnd: Handle, hdc: Handle, bmp_id: u32) {
    if hwnd.is_null() || hdc.is_null() {
        return;
    }
    let mut rc = w32::RECT::default();
    w32::GetClientRect(hwnd, &mut rc);
    let bg = w32::GetSysColorBrush(w32::COLOR_BTNFACE);
    w32::FillRect(hdc, &rc, bg);
    w32::DrawEdge(hdc, &mut rc, w32::EDGE_RAISED, w32::BF_RECT);
    if bmp_id != 0 {
        let hbmp = ScopedHBitmap::new(gdi::LoadBitmapW(
            crate::runtime::ui_common::current_hmodule(),
            (bmp_id as usize) as *const u16,
        ));
        if hbmp.is_valid() {
            let mut bm = gdi::BITMAP::default();
            if gdi::GetObjectW(
                hbmp.get(),
                size_of::<gdi::BITMAP>() as i32,
                (&mut bm as *mut gdi::BITMAP) as *mut c_void,
            ) == size_of::<gdi::BITMAP>() as i32
            {
                let mem = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
                if mem.is_valid() {
                    let old = w32::SelectObject(mem.get(), hbmp.get());
                    let dx = ((rc.right - rc.left) - bm.bmWidth) / 2;
                    let dy = ((rc.bottom - rc.top) - bm.bmHeight) / 2;
                    w32::BitBlt(
                        hdc,
                        dx,
                        dy,
                        bm.bmWidth,
                        bm.bmHeight,
                        mem.get(),
                        0,
                        0,
                        w32::SRCCOPY,
                    );
                    w32::SelectObject(mem.get(), old);
                }
            }
        }
    }
}
