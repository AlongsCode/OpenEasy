//! Pure-Rust RFC 1951 Deflate (INFLATE) decompressor and IEEE CRC-32 implementation.

use super::{MAX_INFLATE_OUTPUT, MAX_INITIAL_ALLOC};
use crate::model::BindgenError;

const MAX_BITS: usize = 15;
pub(super) const CL_ORDER: [usize; 19] = [
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
];

const LEN_BASE: [usize; 29] = [
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131,
    163, 195, 227, 258,
];
const LEN_EXTRA: [u32; 29] = [
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
];

const DIST_BASE: [usize; 30] = [
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
    2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
];
const DIST_EXTRA: [u32; 30] = [
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13,
    13,
];

/// LSB-first bitstream reader per RFC 1951 §3.1.1.
struct BitReader<'a> {
    data: &'a [u8],
    pos: usize,
    bit_buf: u64,
    bit_cnt: u32,
}

impl<'a> BitReader<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self {
            data,
            pos: 0,
            bit_buf: 0,
            bit_cnt: 0,
        }
    }

    #[inline]
    fn read_bit(&mut self) -> Result<u32, BindgenError> {
        if self.bit_cnt == 0 {
            if self.pos >= self.data.len() {
                return Err(BindgenError::new("unexpected EOF in Deflate bitstream"));
            }
            self.bit_buf = self.data[self.pos] as u64;
            self.pos += 1;
            self.bit_cnt = 8;
        }
        let bit = (self.bit_buf & 1) as u32;
        self.bit_buf >>= 1;
        self.bit_cnt -= 1;
        Ok(bit)
    }

    #[inline]
    fn read_bits(&mut self, count: u32) -> Result<u32, BindgenError> {
        if count == 0 {
            return Ok(0);
        }
        if count > 32 {
            return Err(BindgenError::new(format!(
                "Deflate bit read count {count} exceeds 32"
            )));
        }
        while self.bit_cnt < count {
            if self.pos >= self.data.len() {
                return Err(BindgenError::new("unexpected EOF reading Deflate bits"));
            }
            self.bit_buf |= (self.data[self.pos] as u64) << self.bit_cnt;
            self.pos += 1;
            self.bit_cnt += 8;
        }
        let mask = (1u64 << count) - 1;
        let val = (self.bit_buf & mask) as u32;
        self.bit_buf >>= count;
        self.bit_cnt -= count;
        Ok(val)
    }

    /// Discards remaining bits in the current byte and rewinds any whole buffered bytes.
    fn align_to_byte(&mut self) {
        let discard = self.bit_cnt & 7;
        self.bit_buf >>= discard;
        self.bit_cnt -= discard;
        let rewind_bytes = (self.bit_cnt / 8) as usize;
        self.pos = self.pos.saturating_sub(rewind_bytes);
        self.bit_buf = 0;
        self.bit_cnt = 0;
    }

    fn read_aligned_u16(&mut self) -> Result<u16, BindgenError> {
        let end = self.pos.checked_add(2).ok_or_else(|| {
            BindgenError::new("Deflate uncompressed block header offset overflow")
        })?;
        if end > self.data.len() {
            return Err(BindgenError::new(
                "unexpected EOF in Deflate uncompressed block header",
            ));
        }
        let val = u16::from_le_bytes([self.data[self.pos], self.data[self.pos + 1]]);
        self.pos = end;
        Ok(val)
    }

    fn read_aligned_bytes(&mut self, len: usize) -> Result<&'a [u8], BindgenError> {
        let end = self.pos.checked_add(len).ok_or_else(|| {
            BindgenError::new("Deflate uncompressed block payload offset overflow")
        })?;
        if end > self.data.len() {
            return Err(BindgenError::new(
                "unexpected EOF in Deflate uncompressed block payload",
            ));
        }
        let slice = &self.data[self.pos..end];
        self.pos = end;
        Ok(slice)
    }
}

/// Canonical Huffman decoder following RFC 1951 §3.2.2 (Mark Adler `puff` algorithm).
struct HuffmanTree {
    counts: [u16; MAX_BITS + 1],
    symbols: Vec<u16>,
}

impl HuffmanTree {
    fn from_lengths(lengths: &[u8]) -> Result<Self, BindgenError> {
        if lengths.len() > 1024 {
            return Err(BindgenError::new("Huffman code-length table too large"));
        }
        let mut counts = [0u16; MAX_BITS + 1];
        for &len in lengths {
            if len as usize > MAX_BITS {
                return Err(BindgenError::new(format!(
                    "invalid Huffman code length {len}"
                )));
            }
            if len > 0 {
                counts[len as usize] = counts[len as usize].saturating_add(1);
            }
        }

        // Verify tree is not over-subscribed.
        let mut left: i32 = 1;
        for &c in counts.iter().skip(1) {
            left <<= 1;
            left -= c as i32;
            if left < 0 {
                return Err(BindgenError::new("oversubscribed Huffman tree"));
            }
        }

        let mut offsets = [0usize; MAX_BITS + 1];
        let mut total = 0usize;
        for bits in 1..=MAX_BITS {
            offsets[bits] = total;
            total += counts[bits] as usize;
        }

        let mut symbols = vec![0u16; total];
        for (sym, &len) in lengths.iter().enumerate() {
            if len > 0 {
                let idx = offsets[len as usize];
                symbols[idx] = sym as u16;
                offsets[len as usize] += 1;
            }
        }

        Ok(Self { counts, symbols })
    }

    #[inline]
    fn decode(&self, reader: &mut BitReader<'_>) -> Result<u16, BindgenError> {
        let mut code: i32 = 0;
        let mut first: i32 = 0;
        let mut index: usize = 0;
        for &count_u16 in self.counts.iter().skip(1) {
            code |= reader.read_bit()? as i32;
            let count = count_u16 as i32;
            if code - count < first {
                let sym_idx = index + (code - first) as usize;
                return self
                    .symbols
                    .get(sym_idx)
                    .copied()
                    .ok_or_else(|| BindgenError::new("invalid Huffman symbol lookup"));
            }
            index += count as usize;
            first = (first + count) << 1;
            code <<= 1;
        }
        Err(BindgenError::new("invalid Huffman code in Deflate stream"))
    }
}

/// Decompresses a raw RFC 1951 Deflate stream (no zlib/gzip wrapper).
pub fn inflate_raw(
    input: &[u8],
    size_hint: Option<usize>,
) -> Result<Vec<u8>, BindgenError> {
    let mut reader = BitReader::new(input);
    let initial_cap = size_hint
        .unwrap_or_else(|| input.len().saturating_mul(2))
        .min(MAX_INITIAL_ALLOC);
    let mut out = Vec::with_capacity(initial_cap);

    loop {
        let bfinal = reader.read_bit()?;
        let btype = reader.read_bits(2)?;
        match btype {
            0 => inflate_stored_block(&mut reader, &mut out)?,
            1 => {
                let (litlen, dist) = build_fixed_trees()?;
                inflate_huffman_block(&mut reader, &litlen, &dist, &mut out)?;
            }
            2 => {
                let (litlen, dist) = read_dynamic_trees(&mut reader)?;
                inflate_huffman_block(&mut reader, &litlen, &dist, &mut out)?;
            }
            _ => {
                return Err(BindgenError::new("invalid Deflate block type 3"));
            }
        }
        if bfinal != 0 {
            break;
        }
    }

    Ok(out)
}

fn inflate_stored_block(
    reader: &mut BitReader<'_>,
    out: &mut Vec<u8>,
) -> Result<(), BindgenError> {
    reader.align_to_byte();
    let len = reader.read_aligned_u16()?;
    let nlen = reader.read_aligned_u16()?;
    if len != !nlen {
        return Err(BindgenError::new(format!(
            "Deflate uncompressed block LEN/NLEN mismatch: 0x{len:04x} vs 0x{nlen:04x}"
        )));
    }
    if out.len().saturating_add(len as usize) > MAX_INFLATE_OUTPUT {
        return Err(BindgenError::new(
            "Deflate stored block exceeds maximum output safety cap",
        ));
    }
    let bytes = reader.read_aligned_bytes(len as usize)?;
    out.extend_from_slice(bytes);
    Ok(())
}

fn build_fixed_trees() -> Result<(HuffmanTree, HuffmanTree), BindgenError> {
    let mut litlen_lens = [0u8; 288];
    for len in &mut litlen_lens[0..=143] {
        *len = 8;
    }
    for len in &mut litlen_lens[144..=255] {
        *len = 9;
    }
    for len in &mut litlen_lens[256..=279] {
        *len = 7;
    }
    for len in &mut litlen_lens[280..=287] {
        *len = 8;
    }
    let dist_lens = [5u8; 32];
    Ok((
        HuffmanTree::from_lengths(&litlen_lens)?,
        HuffmanTree::from_lengths(&dist_lens)?,
    ))
}

fn read_dynamic_trees(
    reader: &mut BitReader<'_>,
) -> Result<(HuffmanTree, HuffmanTree), BindgenError> {
    let hlit = reader.read_bits(5)? as usize + 257;
    let hdist = reader.read_bits(5)? as usize + 1;
    let hclen = reader.read_bits(4)? as usize + 4;
    if hlit > 286 || hdist > 32 {
        return Err(BindgenError::new(format!(
            "invalid dynamic Deflate header: HLIT={hlit}, HDIST={hdist}"
        )));
    }

    let mut cl_lens = [0u8; 19];
    for &idx in CL_ORDER.iter().take(hclen) {
        cl_lens[idx] = reader.read_bits(3)? as u8;
    }
    if cl_lens.iter().all(|&l| l == 0) {
        return Err(BindgenError::new(
            "dynamic Deflate block has empty code-length Huffman tree",
        ));
    }
    let cl_tree = HuffmanTree::from_lengths(&cl_lens)?;

    let total_lens = hlit + hdist;
    let mut lengths = Vec::with_capacity(total_lens);
    while lengths.len() < total_lens {
        let sym = cl_tree.decode(reader)?;
        match sym {
            0..=15 => lengths.push(sym as u8),
            16 => {
                let prev = *lengths.last().ok_or_else(|| {
                    BindgenError::new("Deflate repeat code 16 with no preceding length")
                })?;
                let repeat = reader.read_bits(2)? as usize + 3;
                if lengths.len() + repeat > total_lens {
                    return Err(BindgenError::new("Deflate code 16 overflows length table"));
                }
                lengths.resize(lengths.len() + repeat, prev);
            }
            17 => {
                let repeat = reader.read_bits(3)? as usize + 3;
                if lengths.len() + repeat > total_lens {
                    return Err(BindgenError::new("Deflate code 17 overflows length table"));
                }
                lengths.resize(lengths.len() + repeat, 0);
            }
            18 => {
                let repeat = reader.read_bits(7)? as usize + 11;
                if lengths.len() + repeat > total_lens {
                    return Err(BindgenError::new("Deflate code 18 overflows length table"));
                }
                lengths.resize(lengths.len() + repeat, 0);
            }
            _ => {
                return Err(BindgenError::new(format!(
                    "invalid Deflate code-length symbol {sym}"
                )));
            }
        }
    }

    if lengths[256] == 0 {
        return Err(BindgenError::new(
            "dynamic Deflate block missing end-of-block symbol 256",
        ));
    }

    let litlen = HuffmanTree::from_lengths(&lengths[..hlit])?;
    let dist = HuffmanTree::from_lengths(&lengths[hlit..])?;
    Ok((litlen, dist))
}

fn inflate_huffman_block(
    reader: &mut BitReader<'_>,
    litlen: &HuffmanTree,
    dist: &HuffmanTree,
    out: &mut Vec<u8>,
) -> Result<(), BindgenError> {
    loop {
        let sym = litlen.decode(reader)?;
        match sym {
            0..=255 => {
                if out.len() >= MAX_INFLATE_OUTPUT {
                    return Err(BindgenError::new(
                        "Deflate stream exceeds maximum output safety cap",
                    ));
                }
                out.push(sym as u8);
            }
            256 => return Ok(()),
            257..=285 => {
                let len_idx = (sym - 257) as usize;
                let extra_len = reader.read_bits(LEN_EXTRA[len_idx])? as usize;
                let match_len = LEN_BASE[len_idx] + extra_len;

                let dist_sym = dist.decode(reader)? as usize;
                if dist_sym >= DIST_BASE.len() {
                    return Err(BindgenError::new(format!(
                        "invalid Deflate distance symbol {dist_sym}"
                    )));
                }
                let extra_dist = reader.read_bits(DIST_EXTRA[dist_sym])? as usize;
                let distance = DIST_BASE[dist_sym] + extra_dist;
                if distance == 0 || distance > out.len() {
                    return Err(BindgenError::new(format!(
                        "Deflate distance {distance} exceeds output window {}",
                        out.len()
                    )));
                }
                if out.len().saturating_add(match_len) > MAX_INFLATE_OUTPUT {
                    return Err(BindgenError::new(
                        "Deflate match expansion exceeds maximum output safety cap",
                    ));
                }

                // Byte-by-byte copy preserves overlapping RLE matches (distance < match_len).
                out.reserve(match_len);
                for _ in 0..match_len {
                    let b = out[out.len() - distance];
                    out.push(b);
                }
            }
            _ => {
                return Err(BindgenError::new(format!(
                    "invalid Deflate literal/length symbol {sym}"
                )));
            }
        }
    }
}

/// Computes IEEE 802.3 CRC-32 (standard ZIP checksum).
pub fn crc32_ieee(bytes: &[u8]) -> u32 {
    let mut crc = 0xFFFF_FFFFu32;
    for &b in bytes {
        crc ^= b as u32;
        for _ in 0..8 {
            let mask = (crc & 1).wrapping_neg();
            crc = (crc >> 1) ^ (0xEDB8_8320 & mask);
        }
    }
    !crc
}
