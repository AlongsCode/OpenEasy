//! Picture handle size queries and GDI/alpha/color-key blitting.

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::abi::Handle;

use crate::runtime::image;
use crate::runtime::ui_common::{create_hbitmap_premul, w32, ScopedHBitmap, ScopedHDC};

use super::{gdi, map_draw_rop};

pub(crate) unsafe fn query_picture_handle_size(handle: usize) -> Option<(i32, i32)> {
    if handle == 0 {
        return None;
    }
    // 1. Check ert's `载入图片` picture registry first.
    if handle <= i32::MAX as usize {
        if let Some(img) = image::get_picture(handle as i32) {
            if img.width > 0 && img.height > 0 {
                return Some((img.width as i32, img.height as i32));
            }
        }
    }
    // 2. Raw Win32 HBITMAP / HICON handle.
    let gdi_obj = handle as Handle;
    if gdi::GetObjectType(gdi_obj) == gdi::OBJ_BITMAP {
        let mut bm = gdi::BITMAP::default();
        if gdi::GetObjectW(
            gdi_obj,
            size_of::<gdi::BITMAP>() as i32,
            (&mut bm as *mut gdi::BITMAP) as *mut c_void,
        ) == size_of::<gdi::BITMAP>() as i32
            && bm.bmWidth > 0
            && bm.bmHeight > 0
        {
            return Some((bm.bmWidth, bm.bmHeight));
        }
    }
    let mut ii = w32::ICONINFO {
        fIcon: 0,
        xHotspot: 0,
        yHotspot: 0,
        hbmMask: ptr::null_mut(),
        hbmColor: ptr::null_mut(),
    };
    if gdi::GetIconInfo(gdi_obj, &mut ii) != 0 {
        let probe = if !ii.hbmColor.is_null() {
            ii.hbmColor
        } else {
            ii.hbmMask
        };
        let mut res = None;
        if !probe.is_null() {
            let mut bm = gdi::BITMAP::default();
            if gdi::GetObjectW(
                probe,
                size_of::<gdi::BITMAP>() as i32,
                (&mut bm as *mut gdi::BITMAP) as *mut c_void,
            ) == size_of::<gdi::BITMAP>() as i32
                && bm.bmWidth > 0
                && bm.bmHeight > 0
            {
                let h = if !ii.hbmColor.is_null() {
                    bm.bmHeight
                } else {
                    bm.bmHeight / 2
                };
                if h > 0 {
                    res = Some((bm.bmWidth, h));
                }
            }
        }
        if !ii.hbmColor.is_null() {
            w32::DeleteObject(ii.hbmColor);
        }
        if !ii.hbmMask.is_null() {
            w32::DeleteObject(ii.hbmMask);
        }
        return res;
    }
    None
}

#[allow(clippy::too_many_arguments)]
unsafe fn transparent_color_key_blit(
    dst: Handle,
    dx: i32,
    dy: i32,
    dw: i32,
    dh: i32,
    src: Handle,
    sw: i32,
    sh: i32,
    key: u32,
) {
    let scaled_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(dst, dw, dh));
    let scaled_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));
    if !scaled_bmp.is_valid() || !scaled_dc.is_valid() {
        w32::StretchBlt(dst, dx, dy, dw, dh, src, 0, 0, sw, sh, w32::SRCCOPY);
        return;
    }
    let old_scaled = w32::SelectObject(scaled_dc.get(), scaled_bmp.get());
    w32::SetStretchBltMode(scaled_dc.get(), w32::COLORONCOLOR);
    w32::StretchBlt(scaled_dc.get(), 0, 0, dw, dh, src, 0, 0, sw, sh, w32::SRCCOPY);

    let mask_bmp = ScopedHBitmap::new(w32::CreateBitmap(dw, dh, 1, 1, ptr::null()));
    let fg_bmp = ScopedHBitmap::new(gdi::CreateCompatibleBitmap(dst, dw, dh));
    let mask_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));
    let fg_dc = ScopedHDC::new(w32::CreateCompatibleDC(dst));

    if mask_bmp.is_valid() && fg_bmp.is_valid() && mask_dc.is_valid() && fg_dc.is_valid() {
        let old_mask = w32::SelectObject(mask_dc.get(), mask_bmp.get());
        let old_fg = w32::SelectObject(fg_dc.get(), fg_bmp.get());

        w32::SetBkColor(scaled_dc.get(), key & 0x00FF_FFFF);
        w32::BitBlt(mask_dc.get(), 0, 0, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);

        w32::BitBlt(fg_dc.get(), 0, 0, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);
        w32::SetTextColor(fg_dc.get(), 0x0000_0000);
        w32::SetBkColor(fg_dc.get(), 0x00FF_FFFF);
        w32::BitBlt(fg_dc.get(), 0, 0, dw, dh, mask_dc.get(), 0, 0, 0x0022_0326); // DSna

        let saved = w32::SaveDC(dst);
        w32::SetTextColor(dst, 0x0000_0000);
        w32::SetBkColor(dst, 0x00FF_FFFF);
        w32::BitBlt(dst, dx, dy, dw, dh, mask_dc.get(), 0, 0, gdi::SRCAND);
        w32::BitBlt(dst, dx, dy, dw, dh, fg_dc.get(), 0, 0, gdi::SRCPAINT);
        if saved != 0 {
            w32::RestoreDC(dst, saved);
        }

        w32::SelectObject(fg_dc.get(), old_fg);
        w32::SelectObject(mask_dc.get(), old_mask);
    } else {
        w32::BitBlt(dst, dx, dy, dw, dh, scaled_dc.get(), 0, 0, w32::SRCCOPY);
    }
    w32::SelectObject(scaled_dc.get(), old_scaled);
}

#[allow(clippy::too_many_arguments)]
unsafe fn blit_hbitmap(
    hdc: Handle,
    hbmp: Handle,
    bw: i32,
    bh: i32,
    has_alpha: bool,
    x: i32,
    y: i32,
    dst_w: i32,
    dst_h: i32,
    draw_mode: i32,
    allow_alpha: bool,
) -> bool {
    let w = if dst_w >= 0 { dst_w } else { bw };
    let h = if dst_h >= 0 { dst_h } else { bh };
    if w <= 0 || h <= 0 {
        return false;
    }
    let src_dc = ScopedHDC::new(w32::CreateCompatibleDC(hdc));
    if !src_dc.is_valid() {
        return false;
    }
    let old_src = w32::SelectObject(src_dc.get(), hbmp);
    if draw_mode < 0 {
        let key = (-draw_mode) as u32 & 0x00FF_FFFF;
        transparent_color_key_blit(hdc, x, y, w, h, src_dc.get(), bw, bh, key);
    } else if allow_alpha && draw_mode == 1 && has_alpha {
        if !w32::gdi_alpha_blend(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, 255) {
            w32::StretchBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, w32::SRCCOPY);
        }
    } else {
        let rop = map_draw_rop(draw_mode);
        w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);
        if w == bw && h == bh {
            w32::BitBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, rop);
        } else {
            w32::StretchBlt(hdc, x, y, w, h, src_dc.get(), 0, 0, bw, bh, rop);
        }
    }
    w32::SelectObject(src_dc.get(), old_src);
    true
}

#[allow(clippy::too_many_arguments)]
pub(crate) unsafe fn draw_picture_handle(
    hdc: Handle,
    handle: usize,
    x: i32,
    y: i32,
    dst_w: i32,
    dst_h: i32,
    draw_mode: i32,
    allow_alpha: bool,
) -> bool {
    if hdc.is_null() || handle == 0 {
        return false;
    }
    // 1. Check ert's `载入图片` picture registry first.
    if handle <= i32::MAX as usize {
        if let Some(img) = image::get_picture(handle as i32) {
            if img.width > 0 && img.height > 0 {
                let hb = ScopedHBitmap::new(create_hbitmap_premul(&img));
                if hb.is_valid() {
                    return blit_hbitmap(
                        hdc,
                        hb.get(),
                        img.width as i32,
                        img.height as i32,
                        img.has_alpha,
                        x,
                        y,
                        dst_w,
                        dst_h,
                        draw_mode,
                        allow_alpha,
                    );
                }
            }
            return false;
        }
    }
    // 2. Raw Win32 HBITMAP / HICON.
    let gdi_obj = handle as Handle;
    if gdi::GetObjectType(gdi_obj) == gdi::OBJ_BITMAP {
        let mut bm = gdi::BITMAP::default();
        if gdi::GetObjectW(
            gdi_obj,
            size_of::<gdi::BITMAP>() as i32,
            (&mut bm as *mut gdi::BITMAP) as *mut c_void,
        ) != size_of::<gdi::BITMAP>() as i32
            || bm.bmWidth <= 0
            || bm.bmHeight <= 0
        {
            return false;
        }
        let mut has_alpha = false;
        if allow_alpha && draw_mode == 1 && bm.bmBitsPixel == 32 && !bm.bmBits.is_null() {
            let count = (bm.bmWidth as usize) * (bm.bmHeight as usize);
            let bytes = core::slice::from_raw_parts(bm.bmBits as *const u8, count * 4);
            let mut any_nz = false;
            let mut any_non_opaque = false;
            for px in bytes.chunks_exact(4) {
                if px[3] != 0 {
                    any_nz = true;
                }
                if px[3] != 255 {
                    any_non_opaque = true;
                }
                if any_nz && any_non_opaque {
                    break;
                }
            }
            has_alpha = any_nz && any_non_opaque;
        }
        return blit_hbitmap(
            hdc,
            gdi_obj,
            bm.bmWidth,
            bm.bmHeight,
            has_alpha,
            x,
            y,
            dst_w,
            dst_h,
            draw_mode,
            allow_alpha,
        );
    }
    if let Some((iw, ih)) = query_picture_handle_size(handle) {
        let w = if dst_w >= 0 { dst_w } else { iw };
        let h = if dst_h >= 0 { dst_h } else { ih };
        return gdi::DrawIconEx(hdc, x, y, gdi_obj, w, h, 0, ptr::null_mut(), gdi::DI_NORMAL)
            != 0;
    }
    false
}
