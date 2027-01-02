//! ICO / CUR decoder (embedded PNG + DIB XOR/AND mask) and PCX-256 / PCX-1 RLE decoder.

use super::bmp::decode_dib;
use super::png::decode_png;
use super::{check_dims, le16, le32, scan_has_alpha, DecodeLimits, ImageFormat, ImageRgba};

pub(super) fn decode_ico_cur(
    data: &[u8],
    desired_size: i32,
    limits: DecodeLimits,
) -> Option<ImageRgba> {
    if data.len() < 22 {
        return None;
    }
    let fmt = match data[2] {
        1 => ImageFormat::Ico,
        2 => ImageFormat::Cur,
        _ => return None,
    };
    let count = le16(data, 4) as usize;
    if count == 0 || 6usize.checked_add(count.checked_mul(16)?)? > data.len() {
        return None;
    }
    let target = if desired_size > 0 { desired_size } else { 32 };
    let mut best_idx = None;
    let mut best_score = i32::MAX;
    for i in 0..count {
        let e = &data[6 + i * 16..6 + (i + 1) * 16];
        let bytes = le32(e, 8) as usize;
        let off = le32(e, 12) as usize;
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
    let idx = best_idx?;
    let e = &data[6 + idx * 16..6 + (idx + 1) * 16];
    let hotspot_x = if fmt == ImageFormat::Cur { le16(e, 4) } else { 0 };
    let hotspot_y = if fmt == ImageFormat::Cur { le16(e, 6) } else { 0 };
    let bytes = le32(e, 8) as usize;
    let off = le32(e, 12) as usize;
    let frame = &data[off..off + bytes];

    if frame.len() >= 8 && &frame[0..4] == b"\x89PNG" {
        let mut img = decode_png(frame, limits)?;
        img.format = fmt;
        img.hotspot_x = hotspot_x;
        img.hotspot_y = hotspot_y;
        return Some(img);
    }

    let (w, h, mut rgba, xor_end) = decode_dib(frame, None, true, limits)?;
    let has_32_alpha = scan_has_alpha(&rgba) && rgba.chunks_exact(4).any(|p| p[3] != 0);
    if !has_32_alpha {
        // Apply 1-bit bottom-up AND mask
        let wi = w as usize;
        let hi = h as usize;
        let mask_stride = ((wi + 31) / 32) * 4;
        let mask_bytes = mask_stride.checked_mul(hi);
        let mask_end = mask_bytes.and_then(|b| xor_end.checked_add(b));
        if let Some(end) = mask_end.filter(|&end| end <= frame.len()) {
            let mask = &frame[xor_end..end];
            for y in 0..hi {
                let dst_y = hi - 1 - y;
                let mrow = &mask[y * mask_stride..(y + 1) * mask_stride];
                for x in 0..wi {
                    let bit = (mrow[x >> 3] >> (7 - (x & 7))) & 1;
                    rgba[(dst_y * wi + x) * 4 + 3] = if bit != 0 { 0 } else { 255 };
                }
            }
        } else {
            for px in rgba.chunks_exact_mut(4) {
                px[3] = 255;
            }
        }
    }
    let has_alpha = scan_has_alpha(&rgba);
    Some(ImageRgba {
        width: w,
        height: h,
        format: fmt,
        has_alpha,
        hotspot_x,
        hotspot_y,
        rgba,
    })
}

pub(super) fn decode_pcx(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 128 || data[0] != 10 || data[2] != 1 {
        return None;
    }
    let bpp = data[3];
    let xmin = le16(data, 4) as u32;
    let ymin = le16(data, 6) as u32;
    let xmax = le16(data, 8) as u32;
    let ymax = le16(data, 10) as u32;
    if xmax < xmin || ymax < ymin {
        return None;
    }
    let width = xmax - xmin + 1;
    let height = ymax - ymin + 1;
    let out_bytes = check_dims(width, height, limits)?;
    let planes = data[65] as usize;
    let bytes_per_line = le16(data, 66) as usize;
    if planes == 0 || bytes_per_line == 0 {
        return None;
    }
    let wi = width as usize;
    let hi = height as usize;
    match (bpp, planes) {
        (1, 1) => {
            if bytes_per_line < (wi + 7) / 8 {
                return None;
            }
        }
        (8, 1) | (8, 3) => {
            if bytes_per_line < wi {
                return None;
            }
        }
        _ => return None,
    }
    let scanline_bytes = planes.checked_mul(bytes_per_line)?;
    let mut scanline = vec![0u8; scanline_bytes];
    let mut rgba = vec![255u8; out_bytes];

    // Optional trailing 256-color VGA palette (0x0C + 768 bytes)
    let mut vga_pal = [[0u8; 3]; 256];
    let mut has_vga_pal = false;
    if data.len() >= 128 + 769 && data[data.len() - 769] == 0x0C {
        let p = &data[data.len() - 768..];
        for i in 0..256 {
            vga_pal[i] = [p[i * 3], p[i * 3 + 1], p[i * 3 + 2]];
        }
        has_vga_pal = true;
    } else {
        for i in 0..16 {
            vga_pal[i] = [data[16 + i * 3], data[16 + i * 3 + 1], data[16 + i * 3 + 2]];
        }
    }

    let mut pos = 128usize;
    let fmt = if bpp == 1 { ImageFormat::Pcx1 } else { ImageFormat::Pcx256 };

    for y in 0..hi {
        let mut idx = 0usize;
        while idx < scanline_bytes && pos < data.len() {
            let b = data[pos];
            pos += 1;
            if (b & 0xC0) == 0xC0 {
                let cnt = (b & 0x3F) as usize;
                if pos >= data.len() {
                    break;
                }
                let val = data[pos];
                pos += 1;
                for _ in 0..cnt {
                    if idx < scanline_bytes {
                        scanline[idx] = val;
                        idx += 1;
                    }
                }
            } else {
                scanline[idx] = b;
                idx += 1;
            }
        }
        let dst_row = &mut rgba[y * wi * 4..(y + 1) * wi * 4];
        match (bpp, planes) {
            (1, 1) => {
                for x in 0..wi {
                    let bit = (scanline[x >> 3] >> (7 - (x & 7))) & 1;
                    let c = if bit != 0 { 255u8 } else { 0u8 };
                    dst_row[x * 4] = c;
                    dst_row[x * 4 + 1] = c;
                    dst_row[x * 4 + 2] = c;
                    dst_row[x * 4 + 3] = 255;
                }
            }
            (8, 1) => {
                for x in 0..wi {
                    let ci = scanline[x] as usize;
                    let rgb = if has_vga_pal {
                        vga_pal[ci]
                    } else {
                        [ci as u8, ci as u8, ci as u8]
                    };
                    dst_row[x * 4] = rgb[0];
                    dst_row[x * 4 + 1] = rgb[1];
                    dst_row[x * 4 + 2] = rgb[2];
                    dst_row[x * 4 + 3] = 255;
                }
            }
            (8, 3) => {
                for x in 0..wi {
                    dst_row[x * 4] = scanline[x];
                    dst_row[x * 4 + 1] = scanline[bytes_per_line + x];
                    dst_row[x * 4 + 2] = scanline[bytes_per_line * 2 + x];
                    dst_row[x * 4 + 3] = 255;
                }
            }
            _ => return None,
        }
    }

    Some(ImageRgba {
        width,
        height,
        format: fmt,
        has_alpha: false,
        hotspot_x: 0,
        hotspot_y: 0,
        rgba,
    })
}
