//! Pure-Rust RFC 1950 / RFC 1951 Zlib + DEFLATE + PNG decoder.

use super::{be16, be32, check_dims, scan_has_alpha, DecodeLimits, ImageFormat, ImageRgba};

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
        if n > 32 {
            return None;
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
            let end = self.byte_pos.checked_add(rem)?;
            if end > self.data.len() {
                return None;
            }
            out.extend_from_slice(&self.data[self.byte_pos..end]);
            self.byte_pos = end;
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
                if out.len().checked_add(len)? > max_out {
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
                        if dist == 0 || dist > out.len() || out.len().checked_add(length)? > max_out
                        {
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
    let row_bytes = pass_w.checked_mul(bpp_bits)?.checked_add(7)? / 8;
    let bpp_bytes = (bpp_bits / 8).max(1);
    let need = pass_h.checked_mul(row_bytes.checked_add(1)?)?;
    if offset.checked_add(need)? > raw.len() {
        return None;
    }
    let mut out = vec![0u8; pass_h.checked_mul(row_bytes)?];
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
            1 => {
                if v != 0 {
                    255
                } else {
                    0
                }
            }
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

pub(super) fn decode_png(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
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

    while pos.checked_add(12).is_some_and(|end| end <= data.len()) {
        let len = be32(data, pos) as usize;
        let kind = &data[pos + 4..pos + 8];
        pos += 8;
        let Some(chunk_end) = pos.checked_add(len) else {
            break;
        };
        let Some(next_pos) = chunk_end.checked_add(4) else {
            break;
        };
        if next_pos > data.len() {
            break;
        }
        let chunk = &data[pos..chunk_end];
        pos = next_pos; // skip CRC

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
    let max_raw = out_bytes
        .saturating_mul(2)
        .saturating_add((height as usize).saturating_mul(8).saturating_add(1024));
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
                    let px =
                        decode_png_row_pixel(row, px_i, color_type, bit_depth, &palette, &trns);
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
