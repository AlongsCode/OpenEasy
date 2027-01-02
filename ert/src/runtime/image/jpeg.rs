//! Pure-Rust Baseline DCT JPEG decoder (`SOF0` / `SOF1`, 1 & 3 components).

use super::{be16, check_dims, DecodeLimits, ImageFormat, ImageRgba};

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
        if n > 31 {
            return None;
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
    if bits == 0 || bits > 16 {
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

pub(super) fn decode_jpeg(data: &[u8], limits: DecodeLimits) -> Option<ImageRgba> {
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
        if seg_len < 2 || pos.checked_add(seg_len)? > data.len() {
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
                    if i.checked_add(total)? > seg.len() {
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
                        if s > 16 {
                            return None;
                        }
                        let diff = if s > 0 {
                            jpeg_extend(br.read_bits(s as u32)?, s as u32)
                        } else {
                            0
                        };
                        comps[c_idx].dc_pred = comps[c_idx].dc_pred.wrapping_add(diff);
                        coeff[0] = comps[c_idx].dc_pred.wrapping_mul(qt[0] as i32);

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
                            coeff[JPEG_ZIGZAG[k]] = ac.wrapping_mul(qt[k] as i32);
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
