//! Pixel conversion helpers, BMP24 / BMP32 encoders, and BMP / DIB decoder.

use super::{check_dims, le16, le32, le32s, scan_has_alpha, DecodeLimits, ImageFormat, ImageRgba};

pub fn rgba_to_bgra_premul(rgba: &[u8], dst_bgra: &mut [u8]) {
    let n = (rgba.len() / 4).min(dst_bgra.len() / 4);
    for i in 0..n {
        let s = &rgba[i * 4..i * 4 + 4];
        let d = &mut dst_bgra[i * 4..i * 4 + 4];
        let a = s[3] as u32;
        if a == 255 {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            d[3] = 255;
        } else if a == 0 {
            d[0] = 0;
            d[1] = 0;
            d[2] = 0;
            d[3] = 0;
        } else {
            d[0] = ((s[2] as u32 * a + 127) / 255) as u8;
            d[1] = ((s[1] as u32 * a + 127) / 255) as u8;
            d[2] = ((s[0] as u32 * a + 127) / 255) as u8;
            d[3] = a as u8;
        }
    }
}

pub fn rgba_to_bgra_flatten(rgba: &[u8], dst_bgra: &mut [u8], bg_r: u8, bg_g: u8, bg_b: u8) {
    let n = (rgba.len() / 4).min(dst_bgra.len() / 4);
    for i in 0..n {
        let s = &rgba[i * 4..i * 4 + 4];
        let d = &mut dst_bgra[i * 4..i * 4 + 4];
        let a = s[3] as u32;
        if a == 255 {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            d[3] = 255;
        } else if a == 0 {
            d[0] = bg_b;
            d[1] = bg_g;
            d[2] = bg_r;
            d[3] = 255;
        } else {
            let inv = 255 - a;
            d[0] = ((s[2] as u32 * a + bg_b as u32 * inv + 127) / 255) as u8;
            d[1] = ((s[1] as u32 * a + bg_g as u32 * inv + 127) / 255) as u8;
            d[2] = ((s[0] as u32 * a + bg_r as u32 * inv + 127) / 255) as u8;
            d[3] = 255;
        }
    }
}

pub fn encode_bmp24(img: &ImageRgba, bg_r: u8, bg_g: u8, bg_b: u8) -> Vec<u8> {
    if img.is_empty() || img.width > 16_384 || img.height > 16_384 {
        return Vec::new();
    }
    let w = img.width as usize;
    let h = img.height as usize;
    let Some(needed_rgba) = w.checked_mul(h).and_then(|p| p.checked_mul(4)) else {
        return Vec::new();
    };
    if img.rgba.len() < needed_rgba {
        return Vec::new();
    }
    let row_stride = (w * 3 + 3) & !3;
    let Some(pixel_bytes) = row_stride.checked_mul(h) else {
        return Vec::new();
    };
    let Some(total) = 54usize.checked_add(pixel_bytes) else {
        return Vec::new();
    };
    let mut out = vec![0u8; total];
    out[0] = b'B';
    out[1] = b'M';
    out[2..6].copy_from_slice(&(total as u32).to_le_bytes());
    out[10..14].copy_from_slice(&54u32.to_le_bytes());
    out[14..18].copy_from_slice(&40u32.to_le_bytes());
    out[18..22].copy_from_slice(&(w as u32).to_le_bytes());
    out[22..26].copy_from_slice(&(h as u32).to_le_bytes());
    out[26..28].copy_from_slice(&1u16.to_le_bytes());
    out[28..30].copy_from_slice(&24u16.to_le_bytes());
    out[34..38].copy_from_slice(&(pixel_bytes as u32).to_le_bytes());

    for y in 0..h {
        let src_row = &img.rgba[(h - 1 - y) * w * 4..(h - y) * w * 4];
        let dst_row = &mut out[54 + y * row_stride..54 + (y + 1) * row_stride];
        for x in 0..w {
            let s = &src_row[x * 4..x * 4 + 4];
            let a = s[3] as u32;
            if a == 255 {
                dst_row[x * 3] = s[2];
                dst_row[x * 3 + 1] = s[1];
                dst_row[x * 3 + 2] = s[0];
            } else if a == 0 {
                dst_row[x * 3] = bg_b;
                dst_row[x * 3 + 1] = bg_g;
                dst_row[x * 3 + 2] = bg_r;
            } else {
                let inv = 255 - a;
                dst_row[x * 3] = ((s[2] as u32 * a + bg_b as u32 * inv + 127) / 255) as u8;
                dst_row[x * 3 + 1] = ((s[1] as u32 * a + bg_g as u32 * inv + 127) / 255) as u8;
                dst_row[x * 3 + 2] = ((s[0] as u32 * a + bg_r as u32 * inv + 127) / 255) as u8;
            }
        }
    }
    out
}

pub fn encode_bmp32(img: &ImageRgba) -> Vec<u8> {
    if img.is_empty() || img.width > 16_384 || img.height > 16_384 {
        return Vec::new();
    }
    let w = img.width as usize;
    let h = img.height as usize;
    const OFF_BITS: usize = 14 + 108;
    let Some(row_stride) = w.checked_mul(4) else {
        return Vec::new();
    };
    let Some(pixel_bytes) = row_stride.checked_mul(h) else {
        return Vec::new();
    };
    if img.rgba.len() < pixel_bytes {
        return Vec::new();
    }
    let Some(total) = OFF_BITS.checked_add(pixel_bytes) else {
        return Vec::new();
    };
    let mut out = vec![0u8; total];
    out[0] = b'B';
    out[1] = b'M';
    out[2..6].copy_from_slice(&(total as u32).to_le_bytes());
    out[10..14].copy_from_slice(&(OFF_BITS as u32).to_le_bytes());
    out[14..18].copy_from_slice(&108u32.to_le_bytes());
    out[18..22].copy_from_slice(&(w as u32).to_le_bytes());
    out[22..26].copy_from_slice(&(h as u32).to_le_bytes());
    out[26..28].copy_from_slice(&1u16.to_le_bytes());
    out[28..30].copy_from_slice(&32u16.to_le_bytes());
    out[30..34].copy_from_slice(&3u32.to_le_bytes()); // BI_BITFIELDS
    out[34..38].copy_from_slice(&(pixel_bytes as u32).to_le_bytes());
    out[54..58].copy_from_slice(&0x00FF_0000u32.to_le_bytes());
    out[58..62].copy_from_slice(&0x0000_FF00u32.to_le_bytes());
    out[62..66].copy_from_slice(&0x0000_00FFu32.to_le_bytes());
    out[66..70].copy_from_slice(&0xFF00_0000u32.to_le_bytes());
    out[70..74].copy_from_slice(&0x7352_4742u32.to_le_bytes()); // 'sRGB'

    for y in 0..h {
        let src_row = &img.rgba[(h - 1 - y) * row_stride..(h - y) * row_stride];
        let dst_row = &mut out[OFF_BITS + y * row_stride..OFF_BITS + (y + 1) * row_stride];
        for x in 0..w {
            dst_row[x * 4] = src_row[x * 4 + 2];
            dst_row[x * 4 + 1] = src_row[x * 4 + 1];
            dst_row[x * 4 + 2] = src_row[x * 4];
            dst_row[x * 4 + 3] = src_row[x * 4 + 3];
        }
    }
    out
}

fn extract_masked_channel(v: u32, mask: u32) -> u8 {
    if mask == 0 {
        return 0;
    }
    let shift = mask.trailing_zeros();
    let max_val = mask >> shift;
    if max_val == 0 {
        return 0;
    }
    let raw = (v & mask) >> shift;
    if max_val == 255 {
        raw as u8
    } else {
        ((raw as u64 * 255 + (max_val as u64) / 2) / (max_val as u64)) as u8
    }
}

pub(super) fn decode_dib(
    dib: &[u8],
    explicit_pixel_off: Option<usize>,
    is_ico_xor: bool,
    limits: DecodeLimits,
) -> Option<(u32, u32, Vec<u8>, usize)> {
    if dib.len() < 12 {
        return None;
    }
    let hdr_size = le32(dib, 0) as usize;
    let (w, raw_h, bpp, comp, clr_used, pal_entry_size) = if hdr_size == 12 {
        let w = le16(dib, 4) as i32;
        let h = le16(dib, 6) as i32;
        let bpp = le16(dib, 10);
        (w, h, bpp, 0u32, 0u32, 3usize)
    } else if hdr_size >= 40 && dib.len() >= hdr_size {
        let w = le32s(dib, 4);
        let h = le32s(dib, 8);
        let bpp = le16(dib, 14);
        let comp = le32(dib, 16);
        let clr_used = le32(dib, 32);
        (w, h, bpp, comp, clr_used, 4usize)
    } else {
        return None;
    };

    if w <= 0 || raw_h == 0 {
        return None;
    }
    let top_down = raw_h < 0;
    let abs_h = raw_h.unsigned_abs();
    let h = if is_ico_xor && abs_h >= 2 { abs_h / 2 } else { abs_h };
    let w_u = w as u32;
    let out_bytes = check_dims(w_u, h, limits)?;

    // Determine bitfield masks for 16/32-bit BI_BITFIELDS
    let mut r_mask = 0x00FF_0000u32;
    let mut g_mask = 0x0000_FF00u32;
    let mut b_mask = 0x0000_00FFu32;
    let mut a_mask = 0u32;
    let mut extra_masks_bytes = 0usize;

    if comp == 3 || comp == 6 {
        let mask_off = if hdr_size >= 52 { 40 } else { hdr_size };
        if dib.len() < mask_off.checked_add(12)? {
            return None;
        }
        r_mask = le32(dib, mask_off);
        g_mask = le32(dib, mask_off + 4);
        b_mask = le32(dib, mask_off + 8);
        if hdr_size >= 56 && dib.len() >= 56 {
            a_mask = le32(dib, 52);
        } else if comp == 6 && dib.len() >= mask_off.checked_add(16)? {
            a_mask = le32(dib, mask_off + 12);
        }
        if hdr_size == 40 {
            extra_masks_bytes = if comp == 6 { 16 } else { 12 };
        }
    } else if bpp == 16 {
        r_mask = 0x7C00;
        g_mask = 0x03E0;
        b_mask = 0x001F;
    }

    let pal_count = if bpp <= 8 {
        if clr_used > 0 {
            (clr_used as usize).min(256)
        } else {
            1usize << bpp
        }
    } else {
        0
    };
    let pal_off = hdr_size.checked_add(extra_masks_bytes)?;
    let pal_bytes = pal_count.checked_mul(pal_entry_size)?;
    let pal_end = pal_off.checked_add(pal_bytes)?;
    if pal_end > dib.len() {
        return None;
    }
    let mut palette = [[0u8; 4]; 256];
    for (i, entry) in palette.iter_mut().take(pal_count).enumerate() {
        let p = &dib[pal_off + i * pal_entry_size..];
        entry[0] = p[2];
        entry[1] = p[1];
        entry[2] = p[0];
        entry[3] = 255;
    }

    let pixel_off = explicit_pixel_off.unwrap_or(pal_end);
    if pixel_off > dib.len() {
        return None;
    }
    let pixels = &dib[pixel_off..];
    let mut rgba = vec![0u8; out_bytes];
    let wi = w_u as usize;
    let hi = h as usize;

    let xor_end;
    if comp == 1 && bpp == 8 {
        // BI_RLE8
        let mut x = 0usize;
        let mut y = 0usize;
        let mut i = 0usize;
        while i + 1 < pixels.len() && y < hi {
            let count = pixels[i] as usize;
            let val = pixels[i + 1];
            i += 2;
            if count > 0 {
                let c = palette[val as usize];
                let dst_y = if top_down { y } else { hi - 1 - y };
                for _ in 0..count {
                    if x < wi {
                        let off = (dst_y * wi + x) * 4;
                        rgba[off..off + 4].copy_from_slice(&c);
                        x += 1;
                    }
                }
            } else {
                match val {
                    0 => {
                        x = 0;
                        y += 1;
                    }
                    1 => break,
                    2 => {
                        if i + 1 >= pixels.len() {
                            break;
                        }
                        x = x.saturating_add(pixels[i] as usize);
                        y = y.saturating_add(pixels[i + 1] as usize);
                        i += 2;
                    }
                    n => {
                        let cnt = n as usize;
                        let dst_y = if top_down { y } else { hi - 1 - y };
                        for k in 0..cnt {
                            if i + k >= pixels.len() {
                                break;
                            }
                            let c = palette[pixels[i + k] as usize];
                            if x < wi {
                                let off = (dst_y * wi + x) * 4;
                                rgba[off..off + 4].copy_from_slice(&c);
                                x += 1;
                            }
                        }
                        i = i.saturating_add((cnt + 1) & !1);
                    }
                }
            }
        }
        xor_end = pixel_off.saturating_add(i).min(dib.len());
    } else if comp == 2 && bpp == 4 {
        // BI_RLE4
        let mut x = 0usize;
        let mut y = 0usize;
        let mut i = 0usize;
        while i + 1 < pixels.len() && y < hi {
            let count = pixels[i] as usize;
            let val = pixels[i + 1];
            i += 2;
            if count > 0 {
                let c0 = palette[(val >> 4) as usize];
                let c1 = palette[(val & 0x0F) as usize];
                let dst_y = if top_down { y } else { hi - 1 - y };
                for k in 0..count {
                    if x < wi {
                        let off = (dst_y * wi + x) * 4;
                        rgba[off..off + 4].copy_from_slice(if (k & 1) == 0 { &c0 } else { &c1 });
                        x += 1;
                    }
                }
            } else {
                match val {
                    0 => {
                        x = 0;
                        y += 1;
                    }
                    1 => break,
                    2 => {
                        if i + 1 >= pixels.len() {
                            break;
                        }
                        x = x.saturating_add(pixels[i] as usize);
                        y = y.saturating_add(pixels[i + 1] as usize);
                        i += 2;
                    }
                    n => {
                        let cnt = n as usize;
                        let dst_y = if top_down { y } else { hi - 1 - y };
                        for k in 0..cnt {
                            let bi = i + (k >> 1);
                            if bi >= pixels.len() {
                                break;
                            }
                            let idx = if (k & 1) == 0 {
                                pixels[bi] >> 4
                            } else {
                                pixels[bi] & 0x0F
                            };
                            if x < wi {
                                let off = (dst_y * wi + x) * 4;
                                rgba[off..off + 4].copy_from_slice(&palette[idx as usize]);
                                x += 1;
                            }
                        }
                        let byte_cnt = (cnt + 1) / 2;
                        i = i.saturating_add((byte_cnt + 1) & !1);
                    }
                }
            }
        }
        xor_end = pixel_off.saturating_add(i).min(dib.len());
    } else if comp == 0 || comp == 3 || comp == 6 {
        let row_bits = wi.checked_mul(bpp as usize)?;
        let row_stride = (row_bits.checked_add(31)? / 32).checked_mul(4)?;
        let total_pixel_bytes = row_stride.checked_mul(hi)?;
        if total_pixel_bytes > pixels.len() {
            return None;
        }
        xor_end = pixel_off.checked_add(total_pixel_bytes)?;
        let mut any_nonzero_alpha = false;
        for y in 0..hi {
            let dst_y = if top_down { y } else { hi - 1 - y };
            let src_row = &pixels[y * row_stride..(y + 1) * row_stride];
            let dst_row = &mut rgba[dst_y * wi * 4..(dst_y + 1) * wi * 4];
            match bpp {
                1 => {
                    for x in 0..wi {
                        let bit = (src_row[x >> 3] >> (7 - (x & 7))) & 1;
                        dst_row[x * 4..x * 4 + 4].copy_from_slice(&palette[bit as usize]);
                    }
                }
                4 => {
                    for x in 0..wi {
                        let b = src_row[x >> 1];
                        let idx = if (x & 1) == 0 { b >> 4 } else { b & 0x0F };
                        dst_row[x * 4..x * 4 + 4].copy_from_slice(&palette[idx as usize]);
                    }
                }
                8 => {
                    for x in 0..wi {
                        dst_row[x * 4..x * 4 + 4].copy_from_slice(&palette[src_row[x] as usize]);
                    }
                }
                16 => {
                    for x in 0..wi {
                        let v = le16(src_row, x * 2) as u32;
                        dst_row[x * 4] = extract_masked_channel(v, r_mask);
                        dst_row[x * 4 + 1] = extract_masked_channel(v, g_mask);
                        dst_row[x * 4 + 2] = extract_masked_channel(v, b_mask);
                        dst_row[x * 4 + 3] = if a_mask != 0 {
                            let a = extract_masked_channel(v, a_mask);
                            if a != 0 {
                                any_nonzero_alpha = true;
                            }
                            a
                        } else {
                            255
                        };
                    }
                }
                24 => {
                    for x in 0..wi {
                        dst_row[x * 4] = src_row[x * 3 + 2];
                        dst_row[x * 4 + 1] = src_row[x * 3 + 1];
                        dst_row[x * 4 + 2] = src_row[x * 3];
                        dst_row[x * 4 + 3] = 255;
                    }
                }
                32 => {
                    for x in 0..wi {
                        if comp == 3 || comp == 6 {
                            let v = le32(src_row, x * 4);
                            dst_row[x * 4] = extract_masked_channel(v, r_mask);
                            dst_row[x * 4 + 1] = extract_masked_channel(v, g_mask);
                            dst_row[x * 4 + 2] = extract_masked_channel(v, b_mask);
                            let a = if a_mask != 0 {
                                extract_masked_channel(v, a_mask)
                            } else {
                                255
                            };
                            if a != 0 {
                                any_nonzero_alpha = true;
                            }
                            dst_row[x * 4 + 3] = a;
                        } else {
                            let a = src_row[x * 4 + 3];
                            if a != 0 {
                                any_nonzero_alpha = true;
                            }
                            dst_row[x * 4] = src_row[x * 4 + 2];
                            dst_row[x * 4 + 1] = src_row[x * 4 + 1];
                            dst_row[x * 4 + 2] = src_row[x * 4];
                            dst_row[x * 4 + 3] = a;
                        }
                    }
                }
                _ => return None,
            }
        }
        // Standard Windows 32-bit BI_RGB BMPs with all-zero alpha bytes are opaque
        if bpp == 32 && comp == 0 && !any_nonzero_alpha && !is_ico_xor {
            for px in rgba.chunks_exact_mut(4) {
                px[3] = 255;
            }
        }
    } else {
        return None;
    }

    Some((w_u, h, rgba, xor_end))
}

pub(super) fn decode_bmp(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 26 || data[0] != b'B' || data[1] != b'M' {
        return None;
    }
    let off_bits = le32(data, 10) as usize;
    let rel_off = if off_bits >= 14 && off_bits <= data.len() {
        Some(off_bits - 14)
    } else {
        None
    };
    let (w, h, rgba, _) = decode_dib(&data[14..], rel_off, false, limits)?;
    let has_alpha = scan_has_alpha(&rgba);
    Some(ImageRgba {
        width: w,
        height: h,
        format: ImageFormat::Bmp,
        has_alpha,
        hotspot_x: 0,
        hotspot_y: 0,
        rgba,
    })
}
