//! 纯 Rust 多帧 GIF87a/GIF89a 解码器。

use crate::runtime::image;

pub(super) struct DecodedAnimFrame {
    pub(super) rgba: Vec<u8>,
    pub(super) delay_ms: u32,
    pub(super) has_alpha: bool,
}

pub(super) struct DecodedAnimation {
    pub(super) width: u32,
    pub(super) height: u32,
    pub(super) frames: Vec<DecodedAnimFrame>,
}

#[inline]
fn le16(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

pub(super) fn decode_gif_animation(data: &[u8]) -> Option<DecodedAnimation> {
    if data.len() < 14
        || &data[0..4] != b"GIF8"
        || (data[4] != b'7' && data[4] != b'9')
        || data[5] != b'a'
    {
        return None;
    }
    let width = le16(data, 6) as u32;
    let height = le16(data, 8) as u32;
    if width == 0 || height == 0 || width > 16_384 || height > 16_384 {
        return None;
    }
    let pixels = (width as u64).checked_mul(height as u64)?;
    if pixels > 64 * 1024 * 1024 {
        return None;
    }
    let canvas_bytes = usize::try_from(pixels.checked_mul(4)?).ok()?;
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

    let wi = width as usize;
    let hi = height as usize;
    let mut canvas = vec![0u8; canvas_bytes];
    let mut frames = Vec::new();
    let mut trans_idx: Option<u8> = None;
    let mut delay_ms: u32 = 100;
    let mut disposal: u8 = 0;

    while pos < data.len() && frames.len() < 1024 {
        let intro = data[pos];
        pos += 1;
        match intro {
            0x3B => break,
            0x21 => {
                if pos >= data.len() {
                    break;
                }
                let label = data[pos];
                pos += 1;
                if label == 0xF9 && pos + 5 <= data.len() && data[pos] == 4 {
                    let gce_packed = data[pos + 1];
                    disposal = (gce_packed >> 2) & 0x07;
                    let delay_cs = le16(data, pos + 2) as u32;
                    delay_ms = if delay_cs >= 2 { delay_cs * 10 } else { 100 };
                    trans_idx = if (gce_packed & 1) != 0 {
                        Some(data[pos + 4])
                    } else {
                        None
                    };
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
                    break;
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
                        break;
                    }
                    for c in data[pos..pos + sz * 3].chunks_exact(3) {
                        lct.push([c[0], c[1], c[2]]);
                    }
                    pos += sz * 3;
                }
                let pal = if has_lct { &lct } else { &gct };
                if pos >= data.len() {
                    break;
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
                let Some(expected) = fw.checked_mul(fh) else {
                    break;
                };
                let Some(indices) = image::lzw_decode_gif(min_cs, &sub, expected) else {
                    break;
                };

                let prev_canvas = if disposal == 3 {
                    Some(canvas.clone())
                } else {
                    None
                };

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
                        canvas[off] = rgb[0];
                        canvas[off + 1] = rgb[1];
                        canvas[off + 2] = rgb[2];
                        canvas[off + 3] = 255;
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
                    let mut src_row = 0usize;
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

                let has_alpha = canvas.chunks_exact(4).any(|px| px[3] != 255);
                frames.push(DecodedAnimFrame {
                    rgba: canvas.clone(),
                    delay_ms,
                    has_alpha,
                });

                if disposal == 2 {
                    let y_end = (top + fh).min(hi);
                    let x_end = (left + fw).min(wi);
                    for y in top..y_end {
                        for x in left..x_end {
                            let off = (y * wi + x) * 4;
                            canvas[off..off + 4].fill(0);
                        }
                    }
                } else if let Some(prev) = prev_canvas {
                    canvas = prev;
                }

                trans_idx = None;
                delay_ms = 100;
                disposal = 0;
            }
            _ => break,
        }
    }

    if frames.is_empty() {
        None
    } else {
        Some(DecodedAnimation {
            width,
            height,
            frames,
        })
    }
}
