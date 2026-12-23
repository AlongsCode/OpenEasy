//! Win32 `CreateDIBSection` bridge, `NotifyLib 1003 / 1030..1032` service, and
//! `载入图片` / `卸载图片` picture handle cache.
//! Supported formats (exact krnln `GetPicDataType` codes `0..=8`):

use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::{Mutex, OnceLock};

use edk::abi::{
    DecodedImageRgba, Handle, ImageDecodeRequest, NotifyLib, NotifyParam, NotifyRet,
};

// 1. Format Codes, DecodeLimits & ImageRgba

#[repr(i32)]
#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub enum ImageFormat {
    #[default]
    Unknown = 0,
    Jpg = 1,
    Bmp = 2,
    Ico = 3,
    Cur = 4,
    Gif = 5,
    Pcx256 = 6,
    Pcx1 = 7,
    Png = 8,
}

#[derive(Copy, Clone, Debug)]
pub struct DecodeLimits {
    pub max_width: u32,
    pub max_height: u32,
    pub max_pixels: u64,
}

impl Default for DecodeLimits {
    fn default() -> Self {
        Self {
            max_width: 16_384,
            max_height: 16_384,
            max_pixels: 64 * 1024 * 1024,
        }
    }
}

#[derive(Clone, Debug, Default)]
pub struct ImageRgba {
    pub width: u32,
    pub height: u32,
    pub format: ImageFormat,
    pub has_alpha: bool,
    pub hotspot_x: u16,
    pub hotspot_y: u16,
    /// Top-down straight RGBA8888 (`width * height * 4` bytes).
    pub rgba: Vec<u8>,
}

impl ImageRgba {
    #[inline]
    pub fn is_empty(&self) -> bool {
        self.width == 0 || self.height == 0 || self.rgba.is_empty()
    }
}

#[inline]
fn check_dims(w: u32, h: u32, limits: DecodeLimits) -> Option<usize> {
    if w == 0 || h == 0 || w > limits.max_width || h > limits.max_height {
        return None;
    }
    let pixels = (w as u64).checked_mul(h as u64)?;
    if pixels > limits.max_pixels {
        return None;
    }
    let bytes = pixels.checked_mul(4)?;
    usize::try_from(bytes).ok()
}

#[inline]
fn scan_has_alpha(rgba: &[u8]) -> bool {
    rgba.chunks_exact(4).any(|px| px[3] != 255)
}

#[inline]
fn le16(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

#[inline]
fn le32(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
fn le32s(b: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
fn be16(b: &[u8], off: usize) -> u16 {
    u16::from_be_bytes([b[off], b[off + 1]])
}

#[inline]
fn be32(b: &[u8], off: usize) -> u32 {
    u32::from_be_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

/// Magic-byte image format sniffer matching `edk/image.hpp::sniff_format` (codes `0..=8`).
pub fn sniff_format(data: &[u8]) -> ImageFormat {
    if data.len() < 6 {
        return ImageFormat::Unknown;
    }
    if data[0] == b'B' && data[1] == b'M' {
        return ImageFormat::Bmp;
    }
    if data[0] == 0xFF && data[1] == 0xD8 {
        return ImageFormat::Jpg;
    }
    if data[0] == 0x89 && data[1] == b'P' && data[2] == b'N' && data[3] == b'G' {
        return ImageFormat::Png;
    }
    if data[0] == 0 && data[1] == 0 && data[3] == 0 && (data[4] != 0 || data[5] != 0) {
        if data[2] == 1 {
            return ImageFormat::Ico;
        }
        if data[2] == 2 {
            return ImageFormat::Cur;
        }
    }
    if &data[0..4] == b"GIF8" && (data[4] == b'7' || data[4] == b'9') && data[5] == b'a' {
        return ImageFormat::Gif;
    }
    if data[0] == 10 && data[2] == 1 {
        if data[1] <= 5 && data[3] == 8 {
            return ImageFormat::Pcx256;
        }
        if data[1] == 3 && data[3] == 1 {
            return ImageFormat::Pcx1;
        }
    }
    ImageFormat::Unknown
}

// 2. Pixel Conversion & BMP24 / BMP32 Encoders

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
    if img.rgba.len() < w * h * 4 {
        return Vec::new();
    }
    let row_stride = (w * 3 + 3) & !3;
    let pixel_bytes = row_stride * h;
    let total = 54 + pixel_bytes;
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
    if img.rgba.len() < w * h * 4 {
        return Vec::new();
    }
    const OFF_BITS: usize = 14 + 108;
    let row_stride = w * 4;
    let pixel_bytes = row_stride * h;
    let total = OFF_BITS + pixel_bytes;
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

// 3. BMP & DIB Decoder (Also Powers ICO/CUR DIB Frames)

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

fn decode_dib(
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
        if dib.len() < mask_off + 12 {
            return None;
        }
        r_mask = le32(dib, mask_off);
        g_mask = le32(dib, mask_off + 4);
        b_mask = le32(dib, mask_off + 8);
        if hdr_size >= 56 && dib.len() >= 56 {
            a_mask = le32(dib, 52);
        } else if comp == 6 && dib.len() >= mask_off + 16 {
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
    let pal_off = hdr_size + extra_masks_bytes;
    let pal_bytes = pal_count * pal_entry_size;
    if pal_off + pal_bytes > dib.len() {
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

    let pixel_off = explicit_pixel_off.unwrap_or(pal_off + pal_bytes);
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
                        i += (cnt + 1) & !1;
                    }
                }
            }
        }
        xor_end = pixel_off + i;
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
                        i += (byte_cnt + 1) & !1;
                    }
                }
            }
        }
        xor_end = pixel_off + i;
    } else if comp == 0 || comp == 3 || comp == 6 {
        let row_bits = wi.checked_mul(bpp as usize)?;
        let row_stride = ((row_bits + 31) / 32) * 4;
        if row_stride.checked_mul(hi)? > pixels.len() {
            return None;
        }
        xor_end = pixel_off + row_stride * hi;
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

fn decode_bmp(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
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

// 4. Pure-Rust RFC 1950 / RFC 1951 Zlib + DEFLATE + PNG Decoder

struct BitReaderLsb<'a> {
    data: &'a [u8],
    byte_pos: usize,
    bit_buf: u64,
    bit_cnt: u32,
}

impl<'a> BitReaderLsb<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self {
            data,
            byte_pos: 0,
            bit_buf: 0,
            bit_cnt: 0,
        }
    }

    #[inline]
    fn ensure(&mut self, n: u32) {
        while self.bit_cnt < n && self.byte_pos < self.data.len() {
            self.bit_buf |= (self.data[self.byte_pos] as u64) << self.bit_cnt;
            self.byte_pos += 1;
            self.bit_cnt += 8;
        }
    }

    #[inline]
    fn read_bits(&mut self, n: u32) -> Option<u32> {
        if n == 0 {
            return Some(0);
        }
        self.ensure(n);
        if self.bit_cnt < n {
            return None;
        }
        let mask = (1u64 << n) - 1;
        let val = (self.bit_buf & mask) as u32;
        self.bit_buf >>= n;
        self.bit_cnt -= n;
        Some(val)
    }

    #[inline]
    fn align_byte(&mut self) {
        let drop = self.bit_cnt & 7;
        self.bit_buf >>= drop;
        self.bit_cnt -= drop;
    }

    #[inline]
    fn read_aligned_u16(&mut self) -> Option<u16> {
        self.align_byte();
        let lo = self.read_bits(8)? as u16;
        let hi = self.read_bits(8)? as u16;
        Some(lo | (hi << 8))
    }

    fn read_aligned_bytes(&mut self, len: usize, out: &mut Vec<u8>) -> Option<()> {
        self.align_byte();
        let mut rem = len;
        while rem > 0 && self.bit_cnt >= 8 {
            out.push((self.bit_buf & 0xFF) as u8);
            self.bit_buf >>= 8;
            self.bit_cnt -= 8;
            rem -= 1;
        }
        if rem > 0 {
            if self.byte_pos + rem > self.data.len() {
                return None;
            }
            out.extend_from_slice(&self.data[self.byte_pos..self.byte_pos + rem]);
            self.byte_pos += rem;
        }
        Some(())
    }
}

struct HuffTable {
    counts: [u16; 16],
    symbols: Vec<u16>,
}

impl HuffTable {
    fn from_lengths(lengths: &[u8]) -> Option<Self> {
        let mut counts = [0u16; 16];
        for &l in lengths {
            if l as usize > 15 {
                return None;
            }
            if l > 0 {
                counts[l as usize] += 1;
            }
        }
        let mut offsets = [0u16; 16];
        let mut total = 0u16;
        for bits in 1..16 {
            offsets[bits] = total;
            total = total.checked_add(counts[bits])?;
        }
        let mut symbols = vec![0u16; total as usize];
        for (sym, &l) in lengths.iter().enumerate() {
            if l > 0 {
                let idx = offsets[l as usize] as usize;
                symbols[idx] = sym as u16;
                offsets[l as usize] += 1;
            }
        }
        Some(Self { counts, symbols })
    }

    fn decode(&self, br: &mut BitReaderLsb<'_>) -> Option<u16> {
        let mut code: i32 = 0;
        let mut first: i32 = 0;
        let mut index: usize = 0;
        for bits in 1..16 {
            code |= br.read_bits(1)? as i32;
            let count = self.counts[bits] as i32;
            if code - count < first {
                return self.symbols.get(index + (code - first) as usize).copied();
            }
            index += count as usize;
            first = (first + count) << 1;
            code <<= 1;
        }
        None
    }
}

fn inflate_zlib(zlib: &[u8], max_out: usize) -> Option<Vec<u8>> {
    if zlib.len() < 6 {
        return None;
    }
    let cmf = zlib[0];
    let flg = zlib[1];
    if (cmf & 0x0F) != 8 || (((cmf as u16) << 8 | flg as u16) % 31) != 0 {
        return None;
    }
    let start = if (flg & 0x20) != 0 { 6 } else { 2 };
    if start >= zlib.len() {
        return None;
    }
    inflate_raw(&zlib[start..], max_out)
}

fn inflate_raw(data: &[u8], max_out: usize) -> Option<Vec<u8>> {
    const LEN_BASE: [u16; 29] = [
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
        131, 163, 195, 227, 258,
    ];
    const LEN_EXTRA: [u32; 29] = [
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
    ];
    const DIST_BASE: [u16; 30] = [
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
        2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
    ];
    const DIST_EXTRA: [u32; 30] = [
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12,
        13, 13,
    ];
    const CL_ORDER: [usize; 19] = [
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
    ];

    let mut br = BitReaderLsb::new(data);
    let mut out = Vec::new();

    loop {
        let bfinal = br.read_bits(1)?;
        let btype = br.read_bits(2)?;
        match btype {
            0 => {
                let len = br.read_aligned_u16()? as usize;
                let nlen = br.read_aligned_u16()?;
                if (len as u16) != !nlen {
                    return None;
                }
                if out.len() + len > max_out {
                    return None;
                }
                br.read_aligned_bytes(len, &mut out)?;
            }
            1 | 2 => {
                let (lit_tbl, dist_tbl) = if btype == 1 {
                    let mut ll = [0u8; 288];
                    for b in &mut ll[0..=143] {
                        *b = 8;
                    }
                    for b in &mut ll[144..=255] {
                        *b = 9;
                    }
                    for b in &mut ll[256..=279] {
                        *b = 7;
                    }
                    for b in &mut ll[280..=287] {
                        *b = 8;
                    }
                    let dl = [5u8; 32];
                    (HuffTable::from_lengths(&ll)?, HuffTable::from_lengths(&dl)?)
                } else {
                    let hlit = br.read_bits(5)? as usize + 257;
                    let hdist = br.read_bits(5)? as usize + 1;
                    let hclen = br.read_bits(4)? as usize + 4;
                    if hlit > 286 || hdist > 30 {
                        return None;
                    }
                    let mut cl_lens = [0u8; 19];
                    for &slot in CL_ORDER.iter().take(hclen) {
                        cl_lens[slot] = br.read_bits(3)? as u8;
                    }
                    let cl_tbl = HuffTable::from_lengths(&cl_lens)?;
                    let total = hlit + hdist;
                    let mut all_lens = Vec::with_capacity(total);
                    while all_lens.len() < total {
                        let sym = cl_tbl.decode(&mut br)?;
                        match sym {
                            0..=15 => all_lens.push(sym as u8),
                            16 => {
                                let prev = *all_lens.last()?;
                                let rep = br.read_bits(2)? as usize + 3;
                                for _ in 0..rep {
                                    all_lens.push(prev);
                                }
                            }
                            17 => {
                                let rep = br.read_bits(3)? as usize + 3;
                                all_lens.resize(all_lens.len() + rep, 0);
                            }
                            18 => {
                                let rep = br.read_bits(7)? as usize + 11;
                                all_lens.resize(all_lens.len() + rep, 0);
                            }
                            _ => return None,
                        }
                    }
                    if all_lens.len() != total {
                        return None;
                    }
                    (
                        HuffTable::from_lengths(&all_lens[..hlit])?,
                        HuffTable::from_lengths(&all_lens[hlit..])?,
                    )
                };

                loop {
                    let sym = lit_tbl.decode(&mut br)?;
                    if sym < 256 {
                        if out.len() >= max_out {
                            return None;
                        }
                        out.push(sym as u8);
                    } else if sym == 256 {
                        break;
                    } else {
                        let li = (sym - 257) as usize;
                        if li >= LEN_BASE.len() {
                            return None;
                        }
                        let length = LEN_BASE[li] as usize + br.read_bits(LEN_EXTRA[li])? as usize;
                        let di = dist_tbl.decode(&mut br)? as usize;
                        if di >= DIST_BASE.len() {
                            return None;
                        }
                        let dist = DIST_BASE[di] as usize + br.read_bits(DIST_EXTRA[di])? as usize;
                        if dist == 0 || dist > out.len() || out.len() + length > max_out {
                            return None;
                        }
                        for _ in 0..length {
                            let b = out[out.len() - dist];
                            out.push(b);
                        }
                    }
                }
            }
            _ => return None,
        }
        if bfinal != 0 {
            break;
        }
    }
    Some(out)
}

#[inline]
fn paeth(a: u8, b: u8, c: u8) -> u8 {
    let a = a as i32;
    let b = b as i32;
    let c = c as i32;
    let p = a + b - c;
    let pa = (p - a).abs();
    let pb = (p - b).abs();
    let pc = (p - c).abs();
    if pa <= pb && pa <= pc {
        a as u8
    } else if pb <= pc {
        b as u8
    } else {
        c as u8
    }
}

fn unfilter_png_pass(
    raw: &[u8],
    offset: &mut usize,
    pass_w: usize,
    pass_h: usize,
    bpp_bits: usize,
) -> Option<Vec<u8>> {
    let row_bytes = (pass_w * bpp_bits + 7) / 8;
    let bpp_bytes = (bpp_bits / 8).max(1);
    let need = pass_h.checked_mul(row_bytes + 1)?;
    if *offset + need > raw.len() {
        return None;
    }
    let mut out = vec![0u8; pass_h * row_bytes];
    for y in 0..pass_h {
        let ftype = raw[*offset];
        *offset += 1;
        let src = &raw[*offset..*offset + row_bytes];
        *offset += row_bytes;
        let cur_off = y * row_bytes;
        for x in 0..row_bytes {
            let left = if x >= bpp_bytes {
                out[cur_off + x - bpp_bytes]
            } else {
                0
            };
            let up = if y > 0 {
                out[cur_off - row_bytes + x]
            } else {
                0
            };
            let up_left = if y > 0 && x >= bpp_bytes {
                out[cur_off - row_bytes + x - bpp_bytes]
            } else {
                0
            };
            let v = match ftype {
                0 => src[x],
                1 => src[x].wrapping_add(left),
                2 => src[x].wrapping_add(up),
                3 => src[x].wrapping_add(((left as u16 + up as u16) >> 1) as u8),
                4 => src[x].wrapping_add(paeth(left, up, up_left)),
                _ => return None,
            };
            out[cur_off + x] = v;
        }
    }
    Some(out)
}

fn decode_png_row_pixel(
    row: &[u8],
    x: usize,
    color_type: u8,
    bit_depth: u8,
    palette: &[[u8; 3]],
    trns: &[u8],
) -> [u8; 4] {
    let sample = |bit_idx: usize| -> u16 {
        match bit_depth {
            1 => ((row[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1) as u16,
            2 => ((row[bit_idx >> 2] >> (6 - (bit_idx & 3) * 2)) & 3) as u16,
            4 => ((row[bit_idx >> 1] >> (4 - (bit_idx & 1) * 4)) & 15) as u16,
            8 => row[bit_idx] as u16,
            16 => be16(row, bit_idx * 2),
            _ => 0,
        }
    };
    let scale_u8 = |v: u16| -> u8 {
        match bit_depth {
            1 => if v != 0 { 255 } else { 0 },
            2 => (v * 85) as u8,
            4 => (v * 17) as u8,
            8 => v as u8,
            16 => (v >> 8) as u8,
            _ => 0,
        }
    };

    match color_type {
        0 => {
            let v = sample(x);
            let g = scale_u8(v);
            let a = if trns.len() >= 2 && v == be16(trns, 0) {
                0
            } else {
                255
            };
            [g, g, g, a]
        }
        2 => {
            let r = sample(x * 3);
            let g = sample(x * 3 + 1);
            let b = sample(x * 3 + 2);
            let a = if trns.len() >= 6
                && r == be16(trns, 0)
                && g == be16(trns, 2)
                && b == be16(trns, 4)
            {
                0
            } else {
                255
            };
            [scale_u8(r), scale_u8(g), scale_u8(b), a]
        }
        3 => {
            let idx = sample(x) as usize;
            let rgb = palette.get(idx).copied().unwrap_or([0, 0, 0]);
            let a = trns.get(idx).copied().unwrap_or(255);
            [rgb[0], rgb[1], rgb[2], a]
        }
        4 => {
            let g = scale_u8(sample(x * 2));
            let a = scale_u8(sample(x * 2 + 1));
            [g, g, g, a]
        }
        6 => {
            let r = scale_u8(sample(x * 4));
            let g = scale_u8(sample(x * 4 + 1));
            let b = scale_u8(sample(x * 4 + 2));
            let a = scale_u8(sample(x * 4 + 3));
            [r, g, b, a]
        }
        _ => [0, 0, 0, 255],
    }
}

fn decode_png(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 33 || &data[0..8] != b"\x89PNG\r\n\x1A\n" {
        return None;
    }
    let mut pos = 8usize;
    let mut width = 0u32;
    let mut height = 0u32;
    let mut bit_depth = 0u8;
    let mut color_type = 0u8;
    let mut interlace = 0u8;
    let mut got_ihdr = false;
    let mut palette: Vec<[u8; 3]> = Vec::new();
    let mut trns: Vec<u8> = Vec::new();
    let mut idat: Vec<u8> = Vec::new();

    while pos + 12 <= data.len() {
        let len = be32(data, pos) as usize;
        let kind = &data[pos + 4..pos + 8];
        pos += 8;
        if pos + len + 4 > data.len() {
            break;
        }
        let chunk = &data[pos..pos + len];
        pos += len + 4; // skip CRC

        match kind {
            b"IHDR" => {
                if len < 13 {
                    return None;
                }
                width = be32(chunk, 0);
                height = be32(chunk, 4);
                bit_depth = chunk[8];
                color_type = chunk[9];
                if chunk[10] != 0 || chunk[11] != 0 {
                    return None;
                }
                interlace = chunk[12];
                got_ihdr = true;
            }
            b"PLTE" => {
                palette.clear();
                for c in chunk.chunks_exact(3) {
                    palette.push([c[0], c[1], c[2]]);
                }
            }
            b"tRNS" => {
                trns.clear();
                trns.extend_from_slice(chunk);
            }
            b"IDAT" => idat.extend_from_slice(chunk),
            b"IEND" => break,
            _ => {}
        }
    }

    if !got_ihdr || idat.is_empty() {
        return None;
    }
    let out_bytes = check_dims(width, height, limits)?;
    let channels: usize = match color_type {
        0 => 1,
        2 => 3,
        3 => 1,
        4 => 2,
        6 => 4,
        _ => return None,
    };
    if !matches!(bit_depth, 1 | 2 | 4 | 8 | 16) {
        return None;
    }
    let bpp_bits = channels * (bit_depth as usize);
    let max_raw = out_bytes.saturating_mul(2).saturating_add(height as usize * 8 + 1024);
    let raw = inflate_zlib(&idat, max_raw)?;
    let mut rgba = vec![0u8; out_bytes];
    let wi = width as usize;
    let hi = height as usize;

    if interlace == 0 {
        let mut off = 0usize;
        let unfiltered = unfilter_png_pass(&raw, &mut off, wi, hi, bpp_bits)?;
        let row_bytes = (wi * bpp_bits + 7) / 8;
        for y in 0..hi {
            let row = &unfiltered[y * row_bytes..(y + 1) * row_bytes];
            for x in 0..wi {
                let px = decode_png_row_pixel(row, x, color_type, bit_depth, &palette, &trns);
                let dst = (y * wi + x) * 4;
                rgba[dst..dst + 4].copy_from_slice(&px);
            }
        }
    } else if interlace == 1 {
        const X_START: [usize; 7] = [0, 4, 0, 2, 0, 1, 0];
        const Y_START: [usize; 7] = [0, 0, 4, 0, 2, 0, 1];
        const X_STEP: [usize; 7] = [8, 8, 4, 4, 2, 2, 1];
        const Y_STEP: [usize; 7] = [8, 8, 8, 4, 4, 2, 2];
        let mut off = 0usize;
        for pass in 0..7 {
            if wi <= X_START[pass] || hi <= Y_START[pass] {
                continue;
            }
            let pw = (wi - X_START[pass] + X_STEP[pass] - 1) / X_STEP[pass];
            let ph = (hi - Y_START[pass] + Y_STEP[pass] - 1) / Y_STEP[pass];
            let unfiltered = unfilter_png_pass(&raw, &mut off, pw, ph, bpp_bits)?;
            let row_bytes = (pw * bpp_bits + 7) / 8;
            for py in 0..ph {
                let row = &unfiltered[py * row_bytes..(py + 1) * row_bytes];
                let dy = Y_START[pass] + py * Y_STEP[pass];
                for px_i in 0..pw {
                    let dx = X_START[pass] + px_i * X_STEP[pass];
                    let px = decode_png_row_pixel(row, px_i, color_type, bit_depth, &palette, &trns);
                    let dst = (dy * wi + dx) * 4;
                    rgba[dst..dst + 4].copy_from_slice(&px);
                }
            }
        }
    } else {
        return None;
    }

    let has_alpha = scan_has_alpha(&rgba);
    Some(ImageRgba {
        width,
        height,
        format: ImageFormat::Png,
        has_alpha,
        hotspot_x: 0,
        hotspot_y: 0,
        rgba,
    })
}

// 5. Pure-Rust GIF87a / GIF89a LZW Decoder

pub(crate) fn lzw_decode_gif(min_code_size: u8, sub_data: &[u8], expected_pixels: usize) -> Option<Vec<u8>> {
    if !(2..=11).contains(&min_code_size) {
        return None;
    }
    let clear_code = 1u16 << min_code_size;
    let eoi_code = clear_code + 1;

    let mut prefix = [0u16; 4096];
    let mut suffix = [0u8; 4096];
    let mut stack = [0u8; 4096];
    for i in 0..(clear_code as usize) {
        suffix[i] = i as u8;
    }

    let mut code_size = (min_code_size + 1) as u32;
    let mut next_code = eoi_code + 1;
    let mut prev_code: Option<u16> = None;
    let mut first_char = 0u8;

    let mut out = Vec::with_capacity(expected_pixels);
    let mut bit_buf: u32 = 0;
    let mut bit_cnt: u32 = 0;
    let mut pos = 0usize;

    while out.len() < expected_pixels {
        while bit_cnt < code_size {
            if pos >= sub_data.len() {
                return Some(out);
            }
            bit_buf |= (sub_data[pos] as u32) << bit_cnt;
            pos += 1;
            bit_cnt += 8;
        }
        let code = (bit_buf & ((1u32 << code_size) - 1)) as u16;
        bit_buf >>= code_size;
        bit_cnt -= code_size;

        if code == clear_code {
            code_size = (min_code_size + 1) as u32;
            next_code = eoi_code + 1;
            prev_code = None;
            continue;
        }
        if code == eoi_code {
            break;
        }

        let mut sp = 0usize;
        let mut cur = code;
        if cur >= next_code {
            if cur > next_code || prev_code.is_none() {
                break;
            }
            stack[sp] = first_char;
            sp += 1;
            cur = prev_code.unwrap();
        }
        while cur >= clear_code {
            if sp >= 4096 {
                return None;
            }
            stack[sp] = suffix[cur as usize];
            sp += 1;
            cur = prefix[cur as usize];
        }
        first_char = suffix[cur as usize];
        if sp >= 4096 {
            return None;
        }
        stack[sp] = first_char;
        sp += 1;

        while sp > 0 && out.len() < expected_pixels {
            sp -= 1;
            out.push(stack[sp]);
        }

        if let Some(prev) = prev_code {
            if next_code < 4096 {
                prefix[next_code as usize] = prev;
                suffix[next_code as usize] = first_char;
                next_code += 1;
                if next_code == (1u16 << code_size) && code_size < 12 {
                    code_size += 1;
                }
            }
        }
        prev_code = Some(code);
    }
    Some(out)
}

fn decode_gif(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 14 || &data[0..4] != b"GIF8" {
        return None;
    }
    let width = le16(data, 6) as u32;
    let height = le16(data, 8) as u32;
    let out_bytes = check_dims(width, height, limits)?;
    let packed = data[10];
    let has_gct = (packed & 0x80) != 0;
    let gct_size = if has_gct { 1usize << ((packed & 7) + 1) } else { 0 };
    let mut pos = 13usize;
    let mut gct: Vec<[u8; 3]> = Vec::new();
    if has_gct {
        if pos + gct_size * 3 > data.len() {
            return None;
        }
        for c in data[pos..pos + gct_size * 3].chunks_exact(3) {
            gct.push([c[0], c[1], c[2]]);
        }
        pos += gct_size * 3;
    }

    let mut trans_idx: Option<u8> = None;
    let mut rgba = vec![0u8; out_bytes];
    let wi = width as usize;
    let hi = height as usize;

    while pos < data.len() {
        let intro = data[pos];
        pos += 1;
        match intro {
            0x3B => break, // Trailer
            0x21 => {
                if pos >= data.len() {
                    break;
                }
                let label = data[pos];
                pos += 1;
                if label == 0xF9 && pos + 5 <= data.len() && data[pos] == 4 {
                    let gce_packed = data[pos + 1];
                    if (gce_packed & 1) != 0 {
                        trans_idx = Some(data[pos + 4]);
                    } else {
                        trans_idx = None;
                    }
                }
                while pos < data.len() {
                    let sz = data[pos] as usize;
                    pos += 1;
                    if sz == 0 || pos + sz > data.len() {
                        break;
                    }
                    pos += sz;
                }
            }
            0x2C => {
                if pos + 9 > data.len() {
                    return None;
                }
                let left = le16(data, pos) as usize;
                let top = le16(data, pos + 2) as usize;
                let fw = le16(data, pos + 4) as usize;
                let fh = le16(data, pos + 6) as usize;
                let fpacked = data[pos + 8];
                pos += 9;

                let has_lct = (fpacked & 0x80) != 0;
                let interlaced = (fpacked & 0x40) != 0;
                let mut lct: Vec<[u8; 3]> = Vec::new();
                if has_lct {
                    let sz = 1usize << ((fpacked & 7) + 1);
                    if pos + sz * 3 > data.len() {
                        return None;
                    }
                    for c in data[pos..pos + sz * 3].chunks_exact(3) {
                        lct.push([c[0], c[1], c[2]]);
                    }
                    pos += sz * 3;
                }
                let pal = if has_lct { &lct } else { &gct };
                if pos >= data.len() {
                    return None;
                }
                let min_cs = data[pos];
                pos += 1;
                let mut sub = Vec::new();
                while pos < data.len() {
                    let sz = data[pos] as usize;
                    pos += 1;
                    if sz == 0 {
                        break;
                    }
                    if pos + sz > data.len() {
                        break;
                    }
                    sub.extend_from_slice(&data[pos..pos + sz]);
                    pos += sz;
                }
                let indices = lzw_decode_gif(min_cs, &sub, fw * fh)?;
                let mut src_row = 0usize;
                let mut write_row = |y_in_frame: usize, idx_row: &[u8]| {
                    let dy = top + y_in_frame;
                    if dy >= hi {
                        return;
                    }
                    for (x, &ci) in idx_row.iter().enumerate() {
                        let dx = left + x;
                        if dx >= wi {
                            continue;
                        }
                        if trans_idx == Some(ci) {
                            continue;
                        }
                        let rgb = pal.get(ci as usize).copied().unwrap_or([0, 0, 0]);
                        let off = (dy * wi + dx) * 4;
                        rgba[off] = rgb[0];
                        rgba[off + 1] = rgb[1];
                        rgba[off + 2] = rgb[2];
                        rgba[off + 3] = 255;
                    }
                };
                if !interlaced {
                    for y in 0..fh {
                        let s = y * fw;
                        if s >= indices.len() {
                            break;
                        }
                        let e = (s + fw).min(indices.len());
                        write_row(y, &indices[s..e]);
                    }
                } else {
                    const STARTS: [usize; 4] = [0, 4, 2, 1];
                    const STEPS: [usize; 4] = [8, 8, 4, 2];
                    for p in 0..4 {
                        let mut y = STARTS[p];
                        while y < fh {
                            let s = src_row * fw;
                            if s >= indices.len() {
                                break;
                            }
                            let e = (s + fw).min(indices.len());
                            write_row(y, &indices[s..e]);
                            src_row += 1;
                            y += STEPS[p];
                        }
                    }
                }
                // Decode first visible frame for static RGBA API
                let has_alpha = scan_has_alpha(&rgba);
                return Some(ImageRgba {
                    width,
                    height,
                    format: ImageFormat::Gif,
                    has_alpha,
                    hotspot_x: 0,
                    hotspot_y: 0,
                    rgba,
                });
            }
            _ => break,
        }
    }
    None
}

// 6. ICO / CUR Decoder (Embedded PNG + DIB XOR/AND Mask)

fn decode_ico_cur(data: &[u8], desired_size: i32, limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 22 {
        return None;
    }
    let fmt = match data[2] {
        1 => ImageFormat::Ico,
        2 => ImageFormat::Cur,
        _ => return None,
    };
    let count = le16(data, 4) as usize;
    if count == 0 || 6 + count * 16 > data.len() {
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
        if xor_end + mask_stride * hi <= frame.len() {
            let mask = &frame[xor_end..xor_end + mask_stride * hi];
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

// 7. PCX-256 (code 6) & PCX-1 (code 7) RLE Decoder

fn decode_pcx(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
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
    let scanline_bytes = planes.checked_mul(bytes_per_line)?;
    let mut scanline = vec![0u8; scanline_bytes];
    let mut rgba = vec![255u8; out_bytes];
    let wi = width as usize;
    let hi = height as usize;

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

// 8. Pure-Rust Baseline DCT JPEG Decoder (`SOF0` / `SOF1`, 1 & 3 Components)

const JPEG_ZIGZAG: [usize; 64] = [
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20,
    13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59,
    52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
];

#[derive(Clone, Default)]
struct JpegHuff {
    counts: [u16; 17],
    symbols: Vec<u8>,
}

impl JpegHuff {
    fn from_dht(bits: &[u8; 16], syms: &[u8]) -> Self {
        let mut counts = [0u16; 17];
        for i in 0..16 {
            counts[i + 1] = bits[i] as u16;
        }
        Self {
            counts,
            symbols: syms.to_vec(),
        }
    }
}

struct JpegBitReader<'a> {
    data: &'a [u8],
    pos: usize,
    buf: u32,
    cnt: u32,
}

impl<'a> JpegBitReader<'a> {
    fn new(data: &'a [u8], pos: usize) -> Self {
        Self {
            data,
            pos,
            buf: 0,
            cnt: 0,
        }
    }

    #[inline]
    fn fill(&mut self) {
        while self.cnt <= 24 && self.pos < self.data.len() {
            let b = self.data[self.pos];
            self.pos += 1;
            if b == 0xFF {
                while self.pos < self.data.len() && self.data[self.pos] == 0xFF {
                    self.pos += 1;
                }
                if self.pos < self.data.len() && self.data[self.pos] == 0x00 {
                    self.pos += 1;
                    self.buf = (self.buf << 8) | 0xFF;
                    self.cnt += 8;
                } else {
                    // Hit next marker (e.g. RST or EOI); rewind before marker
                    self.pos = self.pos.saturating_sub(2);
                    break;
                }
            } else {
                self.buf = (self.buf << 8) | (b as u32);
                self.cnt += 8;
            }
        }
    }

    #[inline]
    fn read_bits(&mut self, n: u32) -> Option<u32> {
        if n == 0 {
            return Some(0);
        }
        if self.cnt < n {
            self.fill();
        }
        if self.cnt < n {
            return None;
        }
        self.cnt -= n;
        Some((self.buf >> self.cnt) & ((1u32 << n) - 1))
    }

    fn decode_huff(&mut self, h: &JpegHuff) -> Option<u8> {
        let mut code: i32 = 0;
        let mut first: i32 = 0;
        let mut idx: usize = 0;
        for bits in 1..=16 {
            code = (code << 1) | (self.read_bits(1)? as i32);
            let cnt = h.counts[bits] as i32;
            if code - cnt < first {
                return h.symbols.get(idx + (code - first) as usize).copied();
            }
            idx += cnt as usize;
            first = (first + cnt) << 1;
        }
        None
    }

    fn reset_restart(&mut self) {
        self.buf = 0;
        self.cnt = 0;
        while self.pos + 1 < self.data.len() {
            if self.data[self.pos] == 0xFF {
                let m = self.data[self.pos + 1];
                if (0xD0..=0xD7).contains(&m) {
                    self.pos += 2;
                    break;
                }
                if m == 0xFF {
                    self.pos += 1;
                    continue;
                }
                break;
            }
            self.pos += 1;
        }
    }
}

#[inline]
fn jpeg_extend(val: u32, bits: u32) -> i32 {
    if bits == 0 {
        return 0;
    }
    let vt = 1u32 << (bits - 1);
    if val < vt {
        (val as i32) - ((1i32 << bits) - 1)
    } else {
        val as i32
    }
}

#[inline]
fn clamp_u8_f32(v: f32) -> u8 {
    v.round().clamp(0.0, 255.0) as u8
}

fn idct_8x8(block: &[i32; 64]) -> [u8; 64] {
    // Precomputed cosine basis C[k][x] = alpha(k) * cos((2x+1)*k*pi/16) / 2
    const COS_TBL: [[f32; 8]; 8] = {
        // Compile-time exact values
        const C1: f32 = 0.980_785_3;
        const C2: f32 = 0.923_879_5;
        const C3: f32 = 0.831_469_6;
        const C4: f32 = 0.707_106_77;
        const C5: f32 = 0.555_570_24;
        const C6: f32 = 0.382_683_43;
        const C7: f32 = 0.195_090_32;
        [
            [C4, C4, C4, C4, C4, C4, C4, C4],
            [C1, C3, C5, C7, -C7, -C5, -C3, -C1],
            [C2, C6, -C6, -C2, -C2, -C6, C6, C2],
            [C3, -C7, -C1, -C5, C5, C1, C7, -C3],
            [C4, -C4, -C4, C4, C4, -C4, -C4, C4],
            [C5, -C1, C7, C3, -C3, -C7, C1, -C5],
            [C6, -C2, C2, -C6, -C6, C2, -C2, C6],
            [C7, -C5, C3, -C1, C1, -C3, C5, -C7],
        ]
    };

    let mut tmp = [0.0f32; 64];
    for r in 0..8 {
        let base = r * 8;
        for x in 0..8 {
            let mut sum = 0.0f32;
            for u in 0..8 {
                let coeff = block[base + u] as f32;
                if coeff != 0.0 {
                    sum += coeff * COS_TBL[u][x];
                }
            }
            tmp[base + x] = sum * 0.5;
        }
    }
    let mut out = [0u8; 64];
    for c in 0..8 {
        for y in 0..8 {
            let mut sum = 0.0f32;
            for v in 0..8 {
                sum += tmp[v * 8 + c] * COS_TBL[v][y];
            }
            out[y * 8 + c] = clamp_u8_f32(sum * 0.5 + 128.0);
        }
    }
    out
}

#[derive(Copy, Clone, Default)]
struct JpegComp {
    id: u8,
    h_samp: usize,
    v_samp: usize,
    qt_id: usize,
    dc_tbl: usize,
    ac_tbl: usize,
    dc_pred: i32,
}

fn decode_jpeg(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
    if data.len() < 4 || data[0] != 0xFF || data[1] != 0xD8 {
        return None;
    }
    let mut pos = 2usize;
    let mut qtables = [[1u16; 64]; 4];
    let mut dc_huffs: [Option<JpegHuff>; 4] = [None, None, None, None];
    let mut ac_huffs: [Option<JpegHuff>; 4] = [None, None, None, None];
    let mut width = 0u32;
    let mut height = 0u32;
    let mut comps = [JpegComp::default(); 4];
    let mut ncomp = 0usize;
    let mut restart_interval = 0usize;
    let mut sos_data_pos = None;

    while pos + 2 <= data.len() {
        while pos < data.len() && data[pos] != 0xFF {
            pos += 1;
        }
        while pos < data.len() && data[pos] == 0xFF {
            pos += 1;
        }
        if pos >= data.len() {
            break;
        }
        let marker = data[pos];
        pos += 1;
        if marker == 0xD9 {
            break;
        }
        if marker == 0x00 || (0xD0..=0xD7).contains(&marker) || marker == 0x01 {
            continue;
        }
        if pos + 2 > data.len() {
            break;
        }
        let seg_len = be16(data, pos) as usize;
        if seg_len < 2 || pos + seg_len > data.len() {
            return None;
        }
        let seg = &data[pos + 2..pos + seg_len];
        pos += seg_len;

        match marker {
            0xDB => {
                // DQT
                let mut i = 0;
                while i < seg.len() {
                    let pq = seg[i] >> 4;
                    let tq = (seg[i] & 0x0F) as usize;
                    i += 1;
                    if tq >= 4 {
                        return None;
                    }
                    if pq == 0 {
                        if i + 64 > seg.len() {
                            return None;
                        }
                        for k in 0..64 {
                            qtables[tq][k] = seg[i + k] as u16;
                        }
                        i += 64;
                    } else {
                        if i + 128 > seg.len() {
                            return None;
                        }
                        for k in 0..64 {
                            qtables[tq][k] = be16(seg, i + k * 2);
                        }
                        i += 128;
                    }
                }
            }
            0xC4 => {
                // DHT
                let mut i = 0;
                while i + 17 <= seg.len() {
                    let tc = seg[i] >> 4;
                    let th = (seg[i] & 0x0F) as usize;
                    if th >= 4 {
                        return None;
                    }
                    let mut bits = [0u8; 16];
                    bits.copy_from_slice(&seg[i + 1..i + 17]);
                    let total: usize = bits.iter().map(|&b| b as usize).sum();
                    i += 17;
                    if i + total > seg.len() {
                        return None;
                    }
                    let h = JpegHuff::from_dht(&bits, &seg[i..i + total]);
                    i += total;
                    if tc == 0 {
                        dc_huffs[th] = Some(h);
                    } else {
                        ac_huffs[th] = Some(h);
                    }
                }
            }
            0xDD => {
                if seg.len() >= 2 {
                    restart_interval = be16(seg, 0) as usize;
                }
            }
            0xC0 | 0xC1 => {
                // SOF0 / SOF1 baseline sequential
                if seg.len() < 6 || seg[0] != 8 {
                    return None;
                }
                height = be16(seg, 1) as u32;
                width = be16(seg, 3) as u32;
                ncomp = seg[5] as usize;
                if (ncomp != 1 && ncomp != 3) || seg.len() < 6 + ncomp * 3 {
                    return None;
                }
                for c in 0..ncomp {
                    let id = seg[6 + c * 3];
                    let sf = seg[7 + c * 3];
                    let qt = seg[8 + c * 3] as usize;
                    let hs = (sf >> 4) as usize;
                    let vs = (sf & 0x0F) as usize;
                    if hs == 0 || vs == 0 || hs > 2 || vs > 2 || qt >= 4 {
                        return None;
                    }
                    comps[c] = JpegComp {
                        id,
                        h_samp: hs,
                        v_samp: vs,
                        qt_id: qt,
                        dc_tbl: 0,
                        ac_tbl: 0,
                        dc_pred: 0,
                    };
                }
            }
            0xDA => {
                // SOS
                if seg.is_empty() {
                    return None;
                }
                let ns = seg[0] as usize;
                if ns != ncomp || seg.len() < 1 + ns * 2 + 3 {
                    return None;
                }
                for s in 0..ns {
                    let cid = seg[1 + s * 2];
                    let td_ta = seg[2 + s * 2];
                    let dc = (td_ta >> 4) as usize;
                    let ac = (td_ta & 0x0F) as usize;
                    if dc >= 4 || ac >= 4 {
                        return None;
                    }
                    if let Some(c) = comps[..ncomp].iter_mut().find(|c| c.id == cid) {
                        c.dc_tbl = dc;
                        c.ac_tbl = ac;
                    }
                }
                sos_data_pos = Some(pos);
                break;
            }
            _ => {}
        }
    }

    let start_pos = sos_data_pos?;
    let out_bytes = check_dims(width, height, limits)?;
    if ncomp == 0 {
        return None;
    }

    let max_h = comps[..ncomp].iter().map(|c| c.h_samp).max().unwrap_or(1);
    let max_v = comps[..ncomp].iter().map(|c| c.v_samp).max().unwrap_or(1);
    let mcu_w = max_h * 8;
    let mcu_h = max_v * 8;
    let mcu_cols = ((width as usize) + mcu_w - 1) / mcu_w;
    let mcu_rows = ((height as usize) + mcu_h - 1) / mcu_h;

    let mut rgba = vec![255u8; out_bytes];
    let wi = width as usize;
    let hi = height as usize;
    let mut br = JpegBitReader::new(data, start_pos);
    let mut mcu_done = 0usize;

    for my in 0..mcu_rows {
        for mx in 0..mcu_cols {
            if restart_interval > 0 && mcu_done > 0 && (mcu_done % restart_interval) == 0 {
                br.reset_restart();
                for c in &mut comps[..ncomp] {
                    c.dc_pred = 0;
                }
            }
            mcu_done += 1;

            // Up to 4 8x8 blocks per component in an MCU (max 2x2 sampling)
            let mut mcu_blocks = [[[0u8; 64]; 4]; 3];
            for c_idx in 0..ncomp {
                let hs = comps[c_idx].h_samp;
                let vs = comps[c_idx].v_samp;
                let qt = &qtables[comps[c_idx].qt_id];
                let dc_h = dc_huffs[comps[c_idx].dc_tbl].as_ref()?;
                let ac_h = ac_huffs[comps[c_idx].ac_tbl].as_ref()?;
                for bv in 0..vs {
                    for bh in 0..hs {
                        let mut coeff = [0i32; 64];
                        let s = br.decode_huff(dc_h)?;
                        let diff = if s > 0 {
                            jpeg_extend(br.read_bits(s as u32)?, s as u32)
                        } else {
                            0
                        };
                        comps[c_idx].dc_pred += diff;
                        coeff[0] = comps[c_idx].dc_pred * (qt[0] as i32);

                        let mut k = 1usize;
                        while k < 64 {
                            let rs = br.decode_huff(ac_h)?;
                            if rs == 0 {
                                break;
                            }
                            let run = (rs >> 4) as usize;
                            let size = (rs & 0x0F) as u32;
                            if size == 0 {
                                if run == 15 {
                                    k += 16;
                                    continue;
                                } else {
                                    break;
                                }
                            }
                            k += run;
                            if k >= 64 {
                                break;
                            }
                            let ac = jpeg_extend(br.read_bits(size)?, size);
                            coeff[JPEG_ZIGZAG[k]] = ac * (qt[k] as i32);
                            k += 1;
                        }
                        mcu_blocks[c_idx][bv * hs + bh] = idct_8x8(&coeff);
                    }
                }
            }

            // Upsample MCU into RGBA canvas
            for py in 0..mcu_h {
                let dy = my * mcu_h + py;
                if dy >= hi {
                    break;
                }
                for px in 0..mcu_w {
                    let dx = mx * mcu_w + px;
                    if dx >= wi {
                        break;
                    }
                    let sample_comp = |ci: usize| -> u8 {
                        let hs = comps[ci].h_samp;
                        let vs = comps[ci].v_samp;
                        let sx = px * hs / max_h;
                        let sy = py * vs / max_v;
                        let bidx = (sy / 8) * hs + (sx / 8);
                        mcu_blocks[ci][bidx][(sy & 7) * 8 + (sx & 7)]
                    };
                    let off = (dy * wi + dx) * 4;
                    if ncomp == 1 {
                        let yv = sample_comp(0);
                        rgba[off] = yv;
                        rgba[off + 1] = yv;
                        rgba[off + 2] = yv;
                        rgba[off + 3] = 255;
                    } else {
                        let yv = sample_comp(0) as f32;
                        let cb = sample_comp(1) as f32 - 128.0;
                        let cr = sample_comp(2) as f32 - 128.0;
                        rgba[off] = clamp_u8_f32(yv + 1.402 * cr);
                        rgba[off + 1] = clamp_u8_f32(yv - 0.344_136 * cb - 0.714_136 * cr);
                        rgba[off + 2] = clamp_u8_f32(yv + 1.772 * cb);
                        rgba[off + 3] = 255;
                    }
                }
            }
        }
    }

    Some(ImageRgba {
        width,
        height,
        format: ImageFormat::Jpg,
        has_alpha: false,
        hotspot_x: 0,
        hotspot_y: 0,
        rgba,
    })
}

// 9. Unified Decode Entry Point

pub fn decode(data: &[u8], desired_icon_size: i32) -> Option<ImageRgba> {
    let limits = DecodeLimits::default();
    match sniff_format(data) {
        ImageFormat::Bmp => decode_bmp(data, limits),
        ImageFormat::Png => decode_png(data, limits),
        ImageFormat::Gif => decode_gif(data, limits),
        ImageFormat::Ico | ImageFormat::Cur => decode_ico_cur(data, desired_icon_size, limits),
        ImageFormat::Pcx256 | ImageFormat::Pcx1 => decode_pcx(data, limits),
        ImageFormat::Jpg => decode_jpeg(data, limits),
        ImageFormat::Unknown => None,
    }
}

// 10. Win32 CreateDIBSection HBITMAP Bridge

#[cfg(windows)]
mod win_gdi {
    use super::*;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct BitmapInfoHeader {
        bi_size: u32,
        bi_width: i32,
        bi_height: i32,
        bi_planes: u16,
        bi_bit_count: u16,
        bi_compression: u32,
        bi_size_image: u32,
        bi_x_pels_per_meter: i32,
        bi_y_pels_per_meter: i32,
        bi_clr_used: u32,
        bi_clr_important: u32,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct BitmapInfo {
        bmi_header: BitmapInfoHeader,
        bmi_colors: [u32; 1],
    }

    #[link(name = "gdi32")]
    extern "system" {
        fn CreateDIBSection(
            hdc: Handle,
            pbmi: *const BitmapInfo,
            usage: u32,
            ppv_bits: *mut *mut c_void,
            h_section: Handle,
            offset: u32,
        ) -> Handle;
        fn DeleteObject(ho: Handle) -> i32;
    }

    pub fn create_hbitmap_flattened(img: &ImageRgba, bg_r: u8, bg_g: u8, bg_b: u8) -> Handle {
        if img.is_empty() {
            return ptr::null_mut();
        }
        let bmi = BitmapInfo {
            bmi_header: BitmapInfoHeader {
                bi_size: core::mem::size_of::<BitmapInfoHeader>() as u32,
                bi_width: img.width as i32,
                bi_height: -(img.height as i32), // top-down
                bi_planes: 1,
                bi_bit_count: 32,
                bi_compression: 0, // BI_RGB
                ..Default::default()
            },
            bmi_colors: [0],
        };
        let mut bits: *mut c_void = ptr::null_mut();
        let hbmp = unsafe {
            CreateDIBSection(ptr::null_mut(), &bmi, 0, &mut bits, ptr::null_mut(), 0)
        };
        if hbmp.is_null() || bits.is_null() {
            if !hbmp.is_null() {
                unsafe { DeleteObject(hbmp) };
            }
            return ptr::null_mut();
        }
        let byte_len = (img.width as usize) * (img.height as usize) * 4;
        let dst = unsafe { core::slice::from_raw_parts_mut(bits as *mut u8, byte_len) };
        rgba_to_bgra_flatten(&img.rgba, dst, bg_r, bg_g, bg_b);
        hbmp
    }
}

#[cfg(windows)]
pub fn create_hbitmap_flattened(img: &ImageRgba, bg_r: u8, bg_g: u8, bg_b: u8) -> Handle {
    win_gdi::create_hbitmap_flattened(img, bg_r, bg_g, bg_b)
}

// 11. NotifyLib 1003 / 1030..1032 Dispatcher & Loaded Picture Cache

struct OwnedRgbaBuf(*mut u8, usize);
unsafe impl Send for OwnedRgbaBuf {}

impl Drop for OwnedRgbaBuf {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                drop(Box::from_raw(core::ptr::slice_from_raw_parts_mut(
                    self.0, self.1,
                )));
            }
            self.0 = ptr::null_mut();
        }
    }
}

fn decoded_allocs() -> &'static Mutex<HashMap<usize, OwnedRgbaBuf>> {
    static MAP: OnceLock<Mutex<HashMap<usize, OwnedRgbaBuf>>> = OnceLock::new();
    MAP.get_or_init(|| Mutex::new(HashMap::new()))
}

fn pic_cache() -> &'static Mutex<HashMap<i32, ImageRgba>> {
    static CACHE: OnceLock<Mutex<HashMap<i32, ImageRgba>>> = OnceLock::new();
    CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

static NEXT_PIC_ID: AtomicI32 = AtomicI32::new(1);

/// Loads an image from raw bytes into the runtime picture cache (`载入图片`).
/// Returns handle ID `>= 1`, or `0` on decode failure.
pub fn load_picture_bytes(data: &[u8]) -> i32 {
    let Some(img) = decode(data, 32) else {
        return 0;
    };
    let id = NEXT_PIC_ID.fetch_add(1, Ordering::Relaxed).max(1);
    let mut g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.insert(id, img);
    id
}

/// Loads an image from a UTF-8 file path into the runtime picture cache (`载入图片`).
pub fn load_picture_file(path: &str) -> i32 {
    if path.is_empty() {
        return 0;
    }
    match std::fs::read(path) {
        Ok(bytes) => load_picture_bytes(&bytes),
        Err(_) => 0,
    }
}

/// Unloads a picture handle previously returned by `载入图片`.
pub fn unload_picture(id: i32) -> bool {
    if id <= 0 {
        return false;
    }
    let mut g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.remove(&id).is_some()
}

/// Retrieves a clone of a cached picture by handle ID.
pub fn get_picture(id: i32) -> Option<ImageRgba> {
    if id <= 0 {
        return None;
    }
    let g = pic_cache().lock().unwrap_or_else(|e| e.into_inner());
    g.get(&id).cloned()
}

/// Dispatches `NotifyLib` `1003` (`NAS_GET_HBITMAP`), `1030` (`NAS_GET_PIC_DATA_TYPE`),
/// `1031` (`NAS_DECODE_IMAGE_RGBA`), and `1032` (`NAS_FREE_DECODED_IMAGE`).
pub fn try_dispatch_notify_image(
    msg: NotifyLib,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    match msg {
        NotifyLib::NAS_GET_HBITMAP => {
            #[cfg(windows)]
            {
                let ptr = p1 as *const u8;
                let len = p2;
                if ptr.is_null() || len == 0 {
                    return Some(0);
                }
                let slice = unsafe { core::slice::from_raw_parts(ptr, len) };
                Some(decode(slice, 32).map_or(0, |img| {
                    create_hbitmap_flattened(&img, 255, 255, 255) as NotifyRet
                }))
            }
            #[cfg(not(windows))]
            {
                let _ = (p1, p2);
                Some(0)
            }
        }
        NotifyLib::NAS_GET_PIC_DATA_TYPE => {
            let ptr = p1 as *const u8;
            let len = p2;
            if ptr.is_null() || len == 0 {
                return Some(ImageFormat::Unknown as NotifyRet);
            }
            let slice = unsafe { core::slice::from_raw_parts(ptr, len) };
            Some(sniff_format(slice) as NotifyRet)
        }
        NotifyLib::NAS_DECODE_IMAGE_RGBA => {
            let req_ptr = p1 as *const ImageDecodeRequest;
            let out_ptr = p2 as *mut DecodedImageRgba;
            if req_ptr.is_null() || out_ptr.is_null() {
                return Some(0);
            }
            let req = unsafe { *req_ptr };
            unsafe { *out_ptr = DecodedImageRgba::zeroed() };
            if req.data.is_null() || req.size == 0 {
                return Some(0);
            }
            let slice = unsafe { core::slice::from_raw_parts(req.data, req.size as usize) };
            let icon_sz = if req.desired_icon_size > 0 {
                req.desired_icon_size
            } else {
                32
            };
            let Some(decoded) = decode(slice, icon_sz) else {
                return Some(0);
            };
            let boxed: Box<[u8]> = decoded.rgba.into_boxed_slice();
            let len = boxed.len();
            let raw_ptr = Box::into_raw(boxed) as *mut u8;
            {
                let mut g = decoded_allocs().lock().unwrap_or_else(|e| e.into_inner());
                g.insert(raw_ptr as usize, OwnedRgbaBuf(raw_ptr, len));
            }
            unsafe {
                *out_ptr = DecodedImageRgba {
                    rgba: raw_ptr,
                    width: decoded.width,
                    height: decoded.height,
                    format: decoded.format as i32,
                    has_alpha: u8::from(decoded.has_alpha),
                    reserved: [0; 3],
                    hotspot_x: decoded.hotspot_x,
                    hotspot_y: decoded.hotspot_y,
                };
            }
            Some(1)
        }
        NotifyLib::NAS_FREE_DECODED_IMAGE => {
            let out_ptr = p1 as *mut DecodedImageRgba;
            if out_ptr.is_null() {
                return Some(0);
            }
            let raw_ptr = unsafe { (*out_ptr).rgba };
            if !raw_ptr.is_null() {
                let mut g = decoded_allocs().lock().unwrap_or_else(|e| e.into_inner());
                g.remove(&(raw_ptr as usize));
            }
            unsafe { *out_ptr = DecodedImageRgba::zeroed() };
            Some(1)
        }
        _ => None,
    }
}

/// Releases all tracked decoded RGBA buffers & loaded pictures on `FREE_LIB_DATA`.
pub fn clear_all() {
    decoded_allocs().lock().unwrap_or_else(|e| e.into_inner()).clear();
    pic_cache().lock().unwrap_or_else(|e| e.into_inner()).clear();
}
