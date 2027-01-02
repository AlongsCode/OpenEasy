//! Pure-Rust GIF87a / GIF89a LZW decoder.

use super::{check_dims, le16, scan_has_alpha, DecodeLimits, ImageFormat, ImageRgba};

pub(crate) fn lzw_decode_gif(
    min_code_size: u8,
    sub_data: &[u8],
    expected_pixels: usize,
) -> Option<Vec<u8>> {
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
            let Some(prev) = prev_code else {
                break;
            };
            if cur > next_code {
                break;
            }
            stack[sp] = first_char;
            sp += 1;
            cur = prev;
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

pub(super) fn decode_gif(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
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

                let frame_pixels = (fw as u64).checked_mul(fh as u64)?;
                if frame_pixels > limits.max_pixels {
                    return None;
                }
                let expected_pixels = usize::try_from(frame_pixels).ok()?;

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
                let indices = lzw_decode_gif(min_cs, &sub, expected_pixels)?;
                let mut src_row = 0usize;
                let mut write_row = |y_in_frame: usize, idx_row: &[u8]| {
                    let Some(dy) = top.checked_add(y_in_frame) else {
                        return;
                    };
                    if dy >= hi {
                        return;
                    }
                    for (x, &ci) in idx_row.iter().enumerate() {
                        let Some(dx) = left.checked_add(x) else {
                            continue;
                        };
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
