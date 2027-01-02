//! Pure-Win32 HBITMAP, alpha-blended image painting, HICON, and HRGN builders.

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::abi::Handle;

use crate::runtime::image::{self, ImageFormat, ImageRgba};

use super::{w32, CLR_DEFAULT, CLR_INVALID};

/// Creates a 32-bit top-down premultiplied BGRA `HBITMAP` (`CreateDIBSection`) ready for `GdiAlphaBlend`.
pub fn create_hbitmap_premul(img: &ImageRgba) -> Handle {
    if img.is_empty() {
        return ptr::null_mut();
    }
    let Some(total) = (img.width as usize)
        .checked_mul(img.height as usize)
        .and_then(|p| p.checked_mul(4))
    else {
        return ptr::null_mut();
    };
    if img.rgba.len() < total {
        return ptr::null_mut();
    }
    let bmi = w32::BITMAPINFO {
        bmiHeader: w32::BITMAPINFOHEADER {
            biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
            biWidth: img.width as i32,
            biHeight: -(img.height as i32),
            biPlanes: 1,
            biBitCount: 32,
            biCompression: w32::BI_RGB,
            ..Default::default()
        },
        bmiColors: [w32::RGBQUAD::default()],
    };
    let mut bits: *mut c_void = ptr::null_mut();
    let hbmp = unsafe {
        w32::CreateDIBSection(
            ptr::null_mut(),
            &bmi,
            w32::DIB_RGB_COLORS,
            &mut bits,
            ptr::null_mut(),
            0,
        )
    };
    if hbmp.is_null() || bits.is_null() {
        if !hbmp.is_null() {
            unsafe { w32::DeleteObject(hbmp) };
        }
        return ptr::null_mut();
    }
    let dst = unsafe { core::slice::from_raw_parts_mut(bits as *mut u8, total) };
    image::rgba_to_bgra_premul(&img.rgba, dst);
    hbmp
}

/// Creates a 32-bit opaque flattened `HBITMAP` composited onto `bg_color` (`COLORREF`).
pub fn create_hbitmap_flattened(img: &ImageRgba, bg_color: u32) -> Handle {
    let r = (bg_color & 0xFF) as u8;
    let g = ((bg_color >> 8) & 0xFF) as u8;
    let b = ((bg_color >> 16) & 0xFF) as u8;
    image::create_hbitmap_flattened(img, r, g, b)
}

/// Unified pure-GDI image painter supporting modes `0=TopLeft`, `1=Tile`, `2=CenterFit`, `3=Stretch`
/// and full per-pixel PNG alpha via dynamic `Gdi32.dll!GdiAlphaBlend`.
#[allow(clippy::too_many_arguments)]
pub unsafe fn draw_image_mode(
    hdc: Handle,
    hbmp: Handle,
    img_w: i32,
    img_h: i32,
    has_alpha: bool,
    client: w32::RECT,
    dirty: Option<w32::RECT>,
    mode: i32,
    bg_color: u32,
    fill_background: bool,
) -> bool {
    if hdc.is_null() {
        return false;
    }
    let clip = dirty.unwrap_or(client);
    let cw = client.right - client.left;
    let ch = client.bottom - client.top;
    if cw <= 0 || ch <= 0 {
        return false;
    }

    let fill_rect_solid = |rc: w32::RECT| {
        if rc.right <= rc.left || rc.bottom <= rc.top {
            return;
        }
        let hbr = w32::CreateSolidBrush(bg_color);
        if !hbr.is_null() {
            w32::FillRect(hdc, &rc, hbr);
            w32::DeleteObject(hbr);
        }
    };

    if hbmp.is_null() || img_w <= 0 || img_h <= 0 {
        if fill_background {
            fill_rect_solid(clip);
        }
        return false;
    }

    let src_dc = w32::CreateCompatibleDC(hdc);
    if src_dc.is_null() {
        return false;
    }
    let old_bmp = w32::SelectObject(src_dc, hbmp);
    if old_bmp.is_null() || (old_bmp as isize) == -1 {
        w32::DeleteDC(src_dc);
        return false;
    }

    let prev_stretch = w32::SetStretchBltMode(hdc, w32::COLORONCOLOR);

    let blit = |dx: i32, dy: i32, dw: i32, dh: i32| {
        if dw <= 0 || dh <= 0 {
            return;
        }
        if has_alpha {
            if !w32::gdi_alpha_blend(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, 255) {
                w32::StretchBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, w32::SRCCOPY);
            }
        } else if dw == img_w && dh == img_h {
            w32::BitBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, w32::SRCCOPY);
        } else {
            w32::StretchBlt(hdc, dx, dy, dw, dh, src_dc, 0, 0, img_w, img_h, w32::SRCCOPY);
        }
    };

    if fill_background && has_alpha {
        fill_rect_solid(clip);
    }

    let fill_outside = |dx: i32, dy: i32, dw: i32, dh: i32| {
        if !fill_background || has_alpha {
            return;
        }
        let bg_rgn = w32::CreateRectRgnIndirect(&clip);
        let img_rgn = w32::CreateRectRgn(dx, dy, dx.saturating_add(dw), dy.saturating_add(dh));
        if !bg_rgn.is_null() && !img_rgn.is_null() {
            w32::CombineRgn(bg_rgn, bg_rgn, img_rgn, w32::RGN_DIFF);
            let hbr = w32::CreateSolidBrush(bg_color);
            if !hbr.is_null() {
                w32::FillRgn(hdc, bg_rgn, hbr);
                w32::DeleteObject(hbr);
            }
        }
        if !img_rgn.is_null() {
            w32::DeleteObject(img_rgn);
        }
        if !bg_rgn.is_null() {
            w32::DeleteObject(bg_rgn);
        }
    };

    match mode {
        1 => {
            // Tile
            let start_x = client.left + (0.max(clip.left - client.left) / img_w) * img_w;
            let start_y = client.top + (0.max(clip.top - client.top) / img_h) * img_h;
            let end_x = client.right.min(clip.right);
            let end_y = client.bottom.min(clip.bottom);
            let mut y = start_y;
            while y < end_y {
                let mut x = start_x;
                while x < end_x {
                    blit(x, y, img_w, img_h);
                    match x.checked_add(img_w) {
                        Some(nx) => x = nx,
                        None => break,
                    }
                }
                match y.checked_add(img_h) {
                    Some(ny) => y = ny,
                    None => break,
                }
            }
        }
        2 => {
            // CenterFit (aspect-preserving, no upscale)
            let sx = (cw as f64) / (img_w as f64);
            let sy = (ch as f64) / (img_h as f64);
            let scale = 1.0_f64.min(sx.min(sy));
            let dw = 1.max(((img_w as f64) * scale).floor() as i32);
            let dh = 1.max(((img_h as f64) * scale).floor() as i32);
            let dx = client.left + (cw - dw) / 2;
            let dy = client.top + (ch - dh) / 2;
            blit(dx, dy, dw, dh);
            fill_outside(dx, dy, dw, dh);
        }
        3 => {
            // Stretch
            blit(client.left, client.top, cw, ch);
        }
        _ => {
            // 0 = TopLeft
            blit(client.left, client.top, img_w, img_h);
            fill_outside(client.left, client.top, img_w, img_h);
        }
    }

    w32::SetStretchBltMode(hdc, prev_stretch);
    w32::SelectObject(src_dc, old_bmp);
    w32::DeleteDC(src_dc);
    true
}

/// Converts a decoded `ImageRgba` into a Win32 `HICON` (or `HCURSOR` when `as_cursor == true`).
pub fn create_hicon_from_rgba(img: &ImageRgba, as_cursor: bool) -> Handle {
    if img.is_empty() || img.width > 1024 || img.height > 1024 {
        return ptr::null_mut();
    }
    let w = img.width as usize;
    let h = img.height as usize;
    let Some(total_bytes) = w.checked_mul(h).and_then(|p| p.checked_mul(4)) else {
        return ptr::null_mut();
    };
    if img.rgba.len() < total_bytes {
        return ptr::null_mut();
    }

    let bmi = w32::BITMAPINFO {
        bmiHeader: w32::BITMAPINFOHEADER {
            biSize: size_of::<w32::BITMAPINFOHEADER>() as u32,
            biWidth: img.width as i32,
            biHeight: -(img.height as i32),
            biPlanes: 1,
            biBitCount: 32,
            biCompression: w32::BI_RGB,
            ..Default::default()
        },
        bmiColors: [w32::RGBQUAD::default()],
    };
    let mut color_bits: *mut c_void = ptr::null_mut();
    let h_color = unsafe {
        w32::CreateDIBSection(
            ptr::null_mut(),
            &bmi,
            w32::DIB_RGB_COLORS,
            &mut color_bits,
            ptr::null_mut(),
            0,
        )
    };
    if h_color.is_null() || color_bits.is_null() {
        if !h_color.is_null() {
            unsafe { w32::DeleteObject(h_color) };
        }
        return ptr::null_mut();
    }

    // CreateIconIndirect expects straight (un-premultiplied) BGRA.
    let dst = unsafe { core::slice::from_raw_parts_mut(color_bits as *mut u8, total_bytes) };
    for (s, d) in img.rgba.chunks_exact(4).zip(dst.chunks_exact_mut(4)) {
        d[0] = s[2];
        d[1] = s[1];
        d[2] = s[0];
        d[3] = s[3];
    }

    let mask_stride = ((w + 15) / 16) * 2;
    let mut mask_bits = vec![0u8; mask_stride * h];
    for y in 0..h {
        let mrow = &mut mask_bits[y * mask_stride..(y + 1) * mask_stride];
        let srow = &img.rgba[y * w * 4..(y + 1) * w * 4];
        for x in 0..w {
            if srow[x * 4 + 3] == 0 {
                mrow[x >> 3] |= 0x80u8 >> (x & 7);
            }
        }
    }
    let h_mask = unsafe {
        w32::CreateBitmap(
            w as i32,
            h as i32,
            1,
            1,
            mask_bits.as_ptr() as *const c_void,
        )
    };
    if h_mask.is_null() {
        unsafe { w32::DeleteObject(h_color) };
        return ptr::null_mut();
    }

    let ii = w32::ICONINFO {
        fIcon: if as_cursor { 0 } else { 1 },
        xHotspot: if as_cursor { img.hotspot_x as u32 } else { 0 },
        yHotspot: if as_cursor { img.hotspot_y as u32 } else { 0 },
        hbmMask: h_mask,
        hbmColor: h_color,
    };
    let h_icon = unsafe { w32::CreateIconIndirect(&ii) };
    unsafe {
        w32::DeleteObject(h_mask);
        w32::DeleteObject(h_color);
    }
    h_icon
}

/// Decodes ICO/CUR (fast path via `CreateIconFromResourceEx`) or PNG/BMP/JPG/GIF/PCX into an `HICON`.
pub fn create_hicon_from_bytes(data: &[u8], desired_size: i32) -> Handle {
    if data.is_empty() {
        return ptr::null_mut();
    }
    let fmt = image::sniff_format(data);
    if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) && data.len() >= 22 {
        let count = u16::from_le_bytes([data[4], data[5]]) as usize;
        if count > 0
            && 6usize
                .checked_add(count.saturating_mul(16))
                .is_some_and(|need| data.len() >= need)
        {
            let target = if desired_size > 0 { desired_size } else { 32 };
            let mut best_idx: Option<usize> = None;
            let mut best_score = i32::MAX;
            for i in 0..count {
                let e = &data[6 + i * 16..6 + (i + 1) * 16];
                let bytes = u32::from_le_bytes([e[8], e[9], e[10], e[11]]) as usize;
                let off = u32::from_le_bytes([e[12], e[13], e[14], e[15]]) as usize;
                if bytes < 8 || off > data.len() || bytes > data.len() - off {
                    continue;
                }
                let ew = if e[0] == 0 { 256 } else { e[0] as i32 };
                let eh = if e[1] == 0 { 256 } else { e[1] as i32 };
                let score = (ew - target).abs() + (eh - target).abs();
                if score < best_score {
                    best_score = score;
                    best_idx = Some(i);
                }
            }
            if let Some(idx) = best_idx {
                let be = &data[6 + idx * 16..6 + (idx + 1) * 16];
                let bytes = u32::from_le_bytes([be[8], be[9], be[10], be[11]]);
                let off = u32::from_le_bytes([be[12], be[13], be[14], be[15]]) as usize;
                let h = unsafe {
                    w32::CreateIconFromResourceEx(
                        data.as_ptr().add(off) as *mut u8,
                        bytes,
                        1,
                        0x0003_0000,
                        target,
                        target,
                        w32::LR_DEFAULTCOLOR,
                    )
                };
                if !h.is_null() {
                    return h;
                }
            }
        }
    }
    if let Some(img) = image::decode(data, desired_size) {
        return create_hicon_from_rgba(&img, false);
    }
    ptr::null_mut()
}

/// Converts an `ImageRgba` into an `HRGN` using batched `ExtCreateRegion` (for `置外形图片`).
pub fn create_region_from_image(img: &ImageRgba, transparent_key: u32) -> Handle {
    if img.is_empty() {
        return ptr::null_mut();
    }
    let Ok(w) = i32::try_from(img.width) else {
        return ptr::null_mut();
    };
    let Ok(h) = i32::try_from(img.height) else {
        return ptr::null_mut();
    };
    let Some(total_bytes) = (img.width as usize)
        .checked_mul(img.height as usize)
        .and_then(|p| p.checked_mul(4))
    else {
        return ptr::null_mut();
    };
    if w <= 0 || h <= 0 || img.rgba.len() < total_bytes {
        return ptr::null_mut();
    }
    let use_key = transparent_key != CLR_INVALID && transparent_key != CLR_DEFAULT;
    let kr = (transparent_key & 0xFF) as u8;
    let kg = ((transparent_key >> 8) & 0xFF) as u8;
    let kb = ((transparent_key >> 16) & 0xFF) as u8;

    #[repr(C)]
    struct RgnBatch {
        hdr: w32::RGNDATAHEADER,
        runs: [w32::RECT; 2000],
    }

    let flush = |accum: &mut Handle, batch: &mut RgnBatch| -> bool {
        if batch.hdr.nCount == 0 {
            return true;
        }
        batch.hdr.nRgnSize = batch.hdr.nCount * (size_of::<w32::RECT>() as u32);
        let total = (size_of::<w32::RGNDATAHEADER>() as u32) + batch.hdr.nRgnSize;
        let part = unsafe {
            w32::ExtCreateRegion(
                ptr::null(),
                total,
                (batch as *const RgnBatch) as *const u8,
            )
        };
        batch.hdr.nCount = 0;
        if part.is_null() {
            return false;
        }
        if accum.is_null() {
            *accum = part;
            return true;
        }
        let res = unsafe { w32::CombineRgn(*accum, *accum, part, w32::RGN_OR) };
        unsafe { w32::DeleteObject(part) };
        res != w32::RGN_ERROR
    };

    let is_transparent = |px: &[u8]| -> bool {
        if px[3] == 0 {
            return true;
        }
        use_key && px[0] == kr && px[1] == kg && px[2] == kb
    };

    let mut batch = Box::new(RgnBatch {
        hdr: w32::RGNDATAHEADER {
            dwSize: size_of::<w32::RGNDATAHEADER>() as u32,
            iType: w32::RDH_RECTANGLES,
            nCount: 0,
            nRgnSize: 0,
            rcBound: w32::RECT::default(),
        },
        runs: [w32::RECT::default(); 2000],
    });
    let mut result: Handle = ptr::null_mut();

    for y in 0..h {
        let row = &img.rgba[(y as usize) * (w as usize) * 4..((y + 1) as usize) * (w as usize) * 4];
        let mut x = 0i32;
        while x < w {
            while x < w && is_transparent(&row[(x as usize) * 4..(x as usize) * 4 + 4]) {
                x += 1;
            }
            if x >= w {
                break;
            }
            let left = x;
            x += 1;
            while x < w && !is_transparent(&row[(x as usize) * 4..(x as usize) * 4 + 4]) {
                x += 1;
            }
            let run = w32::RECT {
                left,
                top: y,
                right: x,
                bottom: y + 1,
            };
            if batch.hdr.nCount == 0 {
                batch.hdr.rcBound = run;
            } else {
                unsafe {
                    let mut bound = batch.hdr.rcBound;
                    w32::UnionRect(&mut bound, &bound, &run);
                    batch.hdr.rcBound = bound;
                }
            }
            let idx = batch.hdr.nCount as usize;
            batch.runs[idx] = run;
            batch.hdr.nCount += 1;
            if batch.hdr.nCount == 2000 && !flush(&mut result, &mut batch) {
                if !result.is_null() {
                    unsafe { w32::DeleteObject(result) };
                }
                return ptr::null_mut();
            }
        }
    }

    if !flush(&mut result, &mut batch) {
        if !result.is_null() {
            unsafe { w32::DeleteObject(result) };
        }
        return ptr::null_mut();
    }
    if result.is_null() {
        unsafe { w32::CreateRectRgn(0, 0, 0, 0) }
    } else {
        result
    }
}
