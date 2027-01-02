//! Win32 `CreateDIBSection` bridge, `NotifyLib 1003 / 1030..1032` service, and
//! `载入图片` / `卸载图片` picture handle cache.
//! Supported formats (exact krnln `GetPicDataType` codes `0..=8`):

mod bmp;
mod gif;
mod ico_pcx;
mod jpeg;
mod png;
mod service;

pub use bmp::{encode_bmp24, encode_bmp32, rgba_to_bgra_flatten, rgba_to_bgra_premul};
pub(crate) use gif::lzw_decode_gif;
#[cfg(windows)]
pub use service::create_hbitmap_flattened;
pub use service::{
    clear_all, get_picture, load_picture_bytes, load_picture_file, try_dispatch_notify_image,
    unload_picture,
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
pub(super) fn check_dims(w: u32, h: u32, limits: DecodeLimits) -> Option<usize> {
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
pub(super) fn scan_has_alpha(rgba: &[u8]) -> bool {
    rgba.chunks_exact(4).any(|px| px[3] != 255)
}

#[inline]
pub(super) fn le16(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

#[inline]
pub(super) fn le32(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
pub(super) fn le32s(b: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
pub(super) fn be16(b: &[u8], off: usize) -> u16 {
    u16::from_be_bytes([b[off], b[off + 1]])
}

#[inline]
pub(super) fn be32(b: &[u8], off: usize) -> u32 {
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

/// Unified decode entry point across BMP / PNG / GIF / ICO / CUR / PCX / JPEG.
pub fn decode(data: &[u8], desired_icon_size: i32) -> Option<ImageRgba> {
    let limits = DecodeLimits::default();
    match sniff_format(data) {
        ImageFormat::Bmp => bmp::decode_bmp(data, limits),
        ImageFormat::Png => png::decode_png(data, limits),
        ImageFormat::Gif => gif::decode_gif(data, limits),
        ImageFormat::Ico | ImageFormat::Cur => {
            ico_pcx::decode_ico_cur(data, desired_icon_size, limits)
        }
        ImageFormat::Pcx256 | ImageFormat::Pcx1 => ico_pcx::decode_pcx(data, limits),
        ImageFormat::Jpg => jpeg::decode_jpeg(data, limits),
        ImageFormat::Unknown => None,
    }
}

#[cfg(test)]
mod malformed_input_tests {
    use super::*;

    #[test]
    fn malformed_pcx_and_png_chunks_fail_safely_without_panic() {
        // PCX with width=16 but bytes_per_line=1 (too narrow for 8bpp scanline)
        let mut pcx = vec![0u8; 140];
        pcx[0] = 10;
        pcx[1] = 5;
        pcx[2] = 1;
        pcx[3] = 8;
        pcx[8..10].copy_from_slice(&15u16.to_le_bytes()); // xmax = 15 => width = 16
        pcx[10..12].copy_from_slice(&0u16.to_le_bytes()); // ymax = 0 => height = 1
        pcx[65] = 1; // planes
        pcx[66..68].copy_from_slice(&1u16.to_le_bytes()); // bytes_per_line < width
        assert!(decode(&pcx, 32).is_none());

        // PNG with huge chunk length that would wrap u32/usize arithmetic if unchecked
        let mut png = Vec::new();
        png.extend_from_slice(b"\x89PNG\r\n\x1A\n");
        png.extend_from_slice(&0xFFFF_FFF0u32.to_be_bytes());
        png.extend_from_slice(b"IHDR");
        png.resize(40, 0);
        assert!(decode(&png, 32).is_none());
    }
}
