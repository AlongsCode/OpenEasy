//! Pure-Rust ZIP archive reader with RFC 1951 Deflate (Stored, Fixed & Dynamic Huffman)
//! and IEEE CRC-32 verification. Zero external dependencies.

use crate::model::BindgenError;

const SIG_LOCAL_FILE_HEADER: u32 = 0x0403_4b50;
const SIG_CENTRAL_DIR_HEADER: u32 = 0x0201_4b50;
const SIG_EOCD: u32 = 0x0605_4b50;
const SIG_ZIP64_EOCD_LOCATOR: u32 = 0x0706_4b50;
const SIG_ZIP64_EOCD: u32 = 0x0606_4b50;

const METHOD_STORED: u16 = 0;
const METHOD_DEFLATE: u16 = 8;

/// Upper bound on pre-allocated `Vec::with_capacity` hints from untrusted ZIP headers.
const MAX_INITIAL_ALLOC: usize = 4 * 1024 * 1024;
/// Upper bound on a single decompressed ZIP entry to prevent deflate/zip-bomb OOMs.
const MAX_INFLATE_OUTPUT: usize = 256 * 1024 * 1024;

/// Metadata for a single entry parsed from a ZIP Central Directory.
#[derive(Debug, Clone)]
pub struct ZipEntry {
    pub name: String,
    pub compression_method: u16,
    pub crc32: u32,
    pub compressed_size: u64,
    pub uncompressed_size: u64,
    pub local_header_offset: u64,
}

/// In-memory ZIP archive reader supporting nested `.aar` -> `classes.jar` extraction.
pub struct ZipArchive<'a> {
    data: &'a [u8],
    entries: Vec<ZipEntry>,
}

impl<'a> ZipArchive<'a> {
    /// Parses the EOCD and Central Directory of a ZIP archive from a byte slice.
    pub fn from_bytes(data: &'a [u8]) -> Result<Self, BindgenError> {
        let eocd_pos = find_eocd(data)?;
        let mut total_entries = read_u16_le(data, eocd_pos + 10)? as u64;
        let mut cd_size = read_u32_le(data, eocd_pos + 12)? as u64;
        let mut cd_offset = read_u32_le(data, eocd_pos + 16)? as u64;

        // Handle ZIP64 EOCD if sentinel values are present.
        if total_entries == 0xFFFF || cd_size == 0xFFFF_FFFF || cd_offset == 0xFFFF_FFFF {
            if let Some((z64_entries, z64_size, z64_offset)) = try_read_zip64_eocd(data, eocd_pos)?
            {
                total_entries = z64_entries;
                cd_size = z64_size;
                cd_offset = z64_offset;
            }
        }

        let cd_start = usize::try_from(cd_offset)
            .map_err(|_| BindgenError::new("ZIP central directory offset overflow"))?;
        let cd_len = usize::try_from(cd_size)
            .map_err(|_| BindgenError::new("ZIP central directory size overflow"))?;
        let cd_end = cd_start
            .checked_add(cd_len)
            .ok_or_else(|| BindgenError::new("ZIP central directory bounds overflow"))?;
        if cd_end > data.len() {
            return Err(BindgenError::new(
                "ZIP central directory extends beyond archive length",
            ));
        }

        let mut entries = Vec::with_capacity(usize::try_from(total_entries).unwrap_or(0).min(4096));
        let mut cursor = cd_start;
        for _ in 0..total_entries {
            let header_end = cursor
                .checked_add(46)
                .ok_or_else(|| BindgenError::new("ZIP central directory header offset overflow"))?;
            if header_end > cd_end {
                return Err(BindgenError::new(
                    "truncated ZIP central directory header",
                ));
            }
            let sig = read_u32_le(data, cursor)?;
            if sig != SIG_CENTRAL_DIR_HEADER {
                return Err(BindgenError::new(format!(
                    "invalid ZIP central directory signature 0x{sig:08x} at offset {cursor}"
                )));
            }

            let compression_method = read_u16_le(data, cursor + 10)?;
            let crc32 = read_u32_le(data, cursor + 16)?;
            let mut compressed_size = read_u32_le(data, cursor + 20)? as u64;
            let mut uncompressed_size = read_u32_le(data, cursor + 24)? as u64;
            let name_len = read_u16_le(data, cursor + 28)? as usize;
            let extra_len = read_u16_le(data, cursor + 30)? as usize;
            let comment_len = read_u16_le(data, cursor + 32)? as usize;
            let mut local_header_offset = read_u32_le(data, cursor + 42)? as u64;

            let name_start = header_end;
            let extra_start = name_start
                .checked_add(name_len)
                .ok_or_else(|| BindgenError::new("ZIP central directory name bounds overflow"))?;
            let comment_start = extra_start
                .checked_add(extra_len)
                .ok_or_else(|| BindgenError::new("ZIP central directory extra bounds overflow"))?;
            let next_cursor = comment_start.checked_add(comment_len).ok_or_else(|| {
                BindgenError::new("ZIP central directory comment bounds overflow")
            })?;
            if next_cursor > cd_end {
                return Err(BindgenError::new(
                    "truncated ZIP central directory variable fields",
                ));
            }

            let raw_name = &data[name_start..extra_start];
            let name = String::from_utf8_lossy(raw_name).replace('\\', "/");

            if uncompressed_size == 0xFFFF_FFFF
                || compressed_size == 0xFFFF_FFFF
                || local_header_offset == 0xFFFF_FFFF
            {
                let extra = &data[extra_start..comment_start];
                apply_zip64_extra(
                    extra,
                    &mut uncompressed_size,
                    &mut compressed_size,
                    &mut local_header_offset,
                )?;
            }

            entries.push(ZipEntry {
                name,
                compression_method,
                crc32,
                compressed_size,
                uncompressed_size,
                local_header_offset,
            });
            cursor = next_cursor;
        }

        Ok(Self { data, entries })
    }

    /// Returns all entries discovered in the Central Directory.
    pub fn entries(&self) -> &[ZipEntry] {
        &self.entries
    }

    /// Finds an entry by exact path (forward-slash normalized).
    pub fn find_entry(&self, name: &str) -> Option<&ZipEntry> {
        self.entries.iter().find(|e| e.name == name)
    }

    /// Extracts and decompresses an entry by name.
    pub fn read_entry_by_name(&self, name: &str) -> Result<Option<Vec<u8>>, BindgenError> {
        match self.find_entry(name) {
            Some(entry) => self.read_entry(entry).map(Some),
            None => Ok(None),
        }
    }

    /// Extracts, decompresses, and CRC-32 verifies a specific ZIP entry.
    pub fn read_entry(&self, entry: &ZipEntry) -> Result<Vec<u8>, BindgenError> {
        let lfh_offset = usize::try_from(entry.local_header_offset)
            .map_err(|_| BindgenError::new("ZIP local header offset overflow"))?;
        let lfh_end = lfh_offset.checked_add(30).ok_or_else(|| {
            BindgenError::new(format!(
                "ZIP local file header offset overflow for '{}'",
                entry.name
            ))
        })?;
        if lfh_end > self.data.len() {
            return Err(BindgenError::new(format!(
                "ZIP local file header out of bounds for '{}'",
                entry.name
            )));
        }
        let sig = read_u32_le(self.data, lfh_offset)?;
        if sig != SIG_LOCAL_FILE_HEADER {
            return Err(BindgenError::new(format!(
                "invalid local file header signature 0x{sig:08x} for '{}'",
                entry.name
            )));
        }

        let lfh_name_len = read_u16_le(self.data, lfh_offset + 26)? as usize;
        let lfh_extra_len = read_u16_le(self.data, lfh_offset + 28)? as usize;
        let data_start = lfh_end
            .checked_add(lfh_name_len)
            .and_then(|v| v.checked_add(lfh_extra_len))
            .ok_or_else(|| BindgenError::new("ZIP local data offset overflow"))?;
        let comp_size = usize::try_from(entry.compressed_size)
            .map_err(|_| BindgenError::new("ZIP compressed size overflow"))?;
        let data_end = data_start
            .checked_add(comp_size)
            .ok_or_else(|| BindgenError::new("ZIP entry slice overflow"))?;
        if data_end > self.data.len() {
            return Err(BindgenError::new(format!(
                "ZIP entry '{}' payload extends beyond EOF",
                entry.name
            )));
        }

        let compressed = &self.data[data_start..data_end];
        let expected_len = usize::try_from(entry.uncompressed_size)
            .map_err(|_| BindgenError::new("ZIP uncompressed size overflow"))?;
        if expected_len > MAX_INFLATE_OUTPUT {
            return Err(BindgenError::new(format!(
                "ZIP entry '{}' claimed uncompressed size {} exceeds safety cap {}",
                entry.name, expected_len, MAX_INFLATE_OUTPUT
            )));
        }

        let decoded = match entry.compression_method {
            METHOD_STORED => {
                if compressed.len() != expected_len {
                    return Err(BindgenError::new(format!(
                        "ZIP stored entry '{}' size mismatch: expected {expected_len}, got {}",
                        entry.name,
                        compressed.len()
                    )));
                }
                compressed.to_vec()
            }
            METHOD_DEFLATE => inflate_raw(compressed, Some(expected_len))?,
            other => {
                return Err(BindgenError::new(format!(
                    "unsupported ZIP compression method {other} for '{}'",
                    entry.name
                )));
            }
        };

        if decoded.len() != expected_len {
            return Err(BindgenError::new(format!(
                "ZIP entry '{}' size mismatch: expected {expected_len}, got {}",
                entry.name,
                decoded.len()
            )));
        }

        let actual_crc = crc32_ieee(&decoded);
        if actual_crc != entry.crc32 {
            return Err(BindgenError::new(format!(
                "ZIP entry '{}' CRC-32 mismatch: expected 0x{:08x}, got 0x{:08x}",
                entry.name, entry.crc32, actual_crc
            )));
        }

        Ok(decoded)
    }
}

fn find_eocd(data: &[u8]) -> Result<usize, BindgenError> {
    if data.len() < 22 {
        return Err(BindgenError::new("input too small to be a valid ZIP archive"));
    }
    let max_start = data.len() - 22;
    let min_start = max_start.saturating_sub(65_535);
    let mut pos = max_start;
    loop {
        if read_u32_le(data, pos)? == SIG_EOCD {
            let comment_len = read_u16_le(data, pos + 20)? as usize;
            if pos
                .checked_add(22)
                .and_then(|v| v.checked_add(comment_len))
                == Some(data.len())
            {
                return Ok(pos);
            }
        }
        if pos == min_start {
            break;
        }
        pos -= 1;
    }
    Err(BindgenError::new(
        "ZIP End of Central Directory (EOCD) record not found",
    ))
}

fn try_read_zip64_eocd(
    data: &[u8],
    eocd_pos: usize,
) -> Result<Option<(u64, u64, u64)>, BindgenError> {
    if eocd_pos < 20 {
        return Ok(None);
    }
    let locator_pos = eocd_pos - 20;
    if read_u32_le(data, locator_pos)? != SIG_ZIP64_EOCD_LOCATOR {
        return Ok(None);
    }
    let z64_offset = read_u64_le(data, locator_pos + 8)?;
    let z64_pos = usize::try_from(z64_offset)
        .map_err(|_| BindgenError::new("ZIP64 EOCD offset overflow"))?;
    let z64_end = z64_pos
        .checked_add(56)
        .ok_or_else(|| BindgenError::new("ZIP64 EOCD bounds overflow"))?;
    if z64_end > data.len() || read_u32_le(data, z64_pos)? != SIG_ZIP64_EOCD {
        return Err(BindgenError::new("invalid ZIP64 EOCD record"));
    }
    let total_entries = read_u64_le(data, z64_pos + 32)?;
    let cd_size = read_u64_le(data, z64_pos + 40)?;
    let cd_offset = read_u64_le(data, z64_pos + 48)?;
    Ok(Some((total_entries, cd_size, cd_offset)))
}

fn apply_zip64_extra(
    extra: &[u8],
    uncompressed_size: &mut u64,
    compressed_size: &mut u64,
    local_header_offset: &mut u64,
) -> Result<(), BindgenError> {
    let mut pos = 0usize;
    while pos.checked_add(4).is_some_and(|e| e <= extra.len()) {
        let header_id = read_u16_le(extra, pos)?;
        let field_size = read_u16_le(extra, pos + 2)? as usize;
        pos += 4;
        let Some(end) = pos.checked_add(field_size).filter(|&e| e <= extra.len()) else {
            break;
        };
        if header_id == 0x0001 {
            let mut inner = pos;
            if *uncompressed_size == 0xFFFF_FFFF
                && inner.checked_add(8).is_some_and(|e| e <= end)
            {
                *uncompressed_size = read_u64_le(extra, inner)?;
                inner += 8;
            }
            if *compressed_size == 0xFFFF_FFFF && inner.checked_add(8).is_some_and(|e| e <= end) {
                *compressed_size = read_u64_le(extra, inner)?;
                inner += 8;
            }
            if *local_header_offset == 0xFFFF_FFFF
                && inner.checked_add(8).is_some_and(|e| e <= end)
            {
                *local_header_offset = read_u64_le(extra, inner)?;
            }
            return Ok(());
        }
        pos = end;
    }
    Ok(())
}

// ============================================================================
// Pure-Rust RFC 1951 Deflate (INFLATE) Implementation
// ============================================================================

const MAX_BITS: usize = 15;
const CL_ORDER: [usize; 19] = [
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

fn read_u16_le(data: &[u8], offset: usize) -> Result<u16, BindgenError> {
    let end = offset
        .checked_add(2)
        .ok_or_else(|| BindgenError::new("offset overflow reading u16"))?;
    if end > data.len() {
        return Err(BindgenError::new("unexpected EOF reading u16"));
    }
    Ok(u16::from_le_bytes([data[offset], data[offset + 1]]))
}

fn read_u32_le(data: &[u8], offset: usize) -> Result<u32, BindgenError> {
    let end = offset
        .checked_add(4)
        .ok_or_else(|| BindgenError::new("offset overflow reading u32"))?;
    if end > data.len() {
        return Err(BindgenError::new("unexpected EOF reading u32"));
    }
    Ok(u32::from_le_bytes([
        data[offset],
        data[offset + 1],
        data[offset + 2],
        data[offset + 3],
    ]))
}

fn read_u64_le(data: &[u8], offset: usize) -> Result<u64, BindgenError> {
    let end = offset
        .checked_add(8)
        .ok_or_else(|| BindgenError::new("offset overflow reading u64"))?;
    if end > data.len() {
        return Err(BindgenError::new("unexpected EOF reading u64"));
    }
    Ok(u64::from_le_bytes([
        data[offset],
        data[offset + 1],
        data[offset + 2],
        data[offset + 3],
        data[offset + 4],
        data[offset + 5],
        data[offset + 6],
        data[offset + 7],
    ]))
}

#[cfg(test)]
pub(crate) mod test_helpers {
    use super::*;

    /// Helper bit-writer for constructing valid RFC 1951 streams in tests.
    pub struct BitWriter {
        bytes: Vec<u8>,
        cur: u8,
        bits: u8,
    }

    impl BitWriter {
        pub fn new() -> Self {
            Self {
                bytes: Vec::new(),
                cur: 0,
                bits: 0,
            }
        }

        pub fn write_bits(&mut self, value: u32, count: u8) {
            for i in 0..count {
                let bit = ((value >> i) & 1) as u8;
                self.cur |= bit << self.bits;
                self.bits += 1;
                if self.bits == 8 {
                    self.bytes.push(self.cur);
                    self.cur = 0;
                    self.bits = 0;
                }
            }
        }

        /// Writes a canonical Huffman code MSB-first per RFC 1951 §3.1.1.
        pub fn write_huffman_msb(&mut self, code: u32, len: u8) {
            for i in (0..len).rev() {
                let bit = (code >> i) & 1;
                self.write_bits(bit, 1);
            }
        }

        pub fn align_byte(&mut self) {
            if self.bits > 0 {
                self.bytes.push(self.cur);
                self.cur = 0;
                self.bits = 0;
            }
        }

        pub fn write_raw_bytes(&mut self, slice: &[u8]) {
            self.align_byte();
            self.bytes.extend_from_slice(slice);
        }

        pub fn finish(mut self) -> Vec<u8> {
            self.align_byte();
            self.bytes
        }
    }

    /// Builds a valid ZIP archive in memory from `(name, method, raw_payload, uncompressed_bytes)`.
    pub fn build_zip(entries: &[(&str, u16, Vec<u8>, &[u8])]) -> Vec<u8> {
        let mut out = Vec::new();
        let mut cd = Vec::new();

        for (name, method, compressed, uncompressed) in entries {
            let lfh_offset = out.len() as u32;
            let crc = crc32_ieee(uncompressed);
            let name_bytes = name.as_bytes();

            // Local File Header
            out.extend_from_slice(&SIG_LOCAL_FILE_HEADER.to_le_bytes());
            out.extend_from_slice(&20u16.to_le_bytes()); // version needed
            out.extend_from_slice(&0u16.to_le_bytes()); // flags
            out.extend_from_slice(&method.to_le_bytes());
            out.extend_from_slice(&0u16.to_le_bytes()); // time
            out.extend_from_slice(&0u16.to_le_bytes()); // date
            out.extend_from_slice(&crc.to_le_bytes());
            out.extend_from_slice(&(compressed.len() as u32).to_le_bytes());
            out.extend_from_slice(&(uncompressed.len() as u32).to_le_bytes());
            out.extend_from_slice(&(name_bytes.len() as u16).to_le_bytes());
            out.extend_from_slice(&0u16.to_le_bytes()); // extra len
            out.extend_from_slice(name_bytes);
            out.extend_from_slice(compressed);

            // Central Directory Header
            cd.extend_from_slice(&SIG_CENTRAL_DIR_HEADER.to_le_bytes());
            cd.extend_from_slice(&20u16.to_le_bytes()); // version made by
            cd.extend_from_slice(&20u16.to_le_bytes()); // version needed
            cd.extend_from_slice(&0u16.to_le_bytes()); // flags
            cd.extend_from_slice(&method.to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes()); // time
            cd.extend_from_slice(&0u16.to_le_bytes()); // date
            cd.extend_from_slice(&crc.to_le_bytes());
            cd.extend_from_slice(&(compressed.len() as u32).to_le_bytes());
            cd.extend_from_slice(&(uncompressed.len() as u32).to_le_bytes());
            cd.extend_from_slice(&(name_bytes.len() as u16).to_le_bytes());
            cd.extend_from_slice(&0u16.to_le_bytes()); // extra len
            cd.extend_from_slice(&0u16.to_le_bytes()); // comment len
            cd.extend_from_slice(&0u16.to_le_bytes()); // disk start
            cd.extend_from_slice(&0u16.to_le_bytes()); // internal attrs
            cd.extend_from_slice(&0u32.to_le_bytes()); // external attrs
            cd.extend_from_slice(&lfh_offset.to_le_bytes());
            cd.extend_from_slice(name_bytes);
        }

        let cd_offset = out.len() as u32;
        let cd_size = cd.len() as u32;
        out.extend_from_slice(&cd);

        // End of Central Directory
        out.extend_from_slice(&SIG_EOCD.to_le_bytes());
        out.extend_from_slice(&0u16.to_le_bytes()); // disk number
        out.extend_from_slice(&0u16.to_le_bytes()); // cd start disk
        out.extend_from_slice(&(entries.len() as u16).to_le_bytes());
        out.extend_from_slice(&(entries.len() as u16).to_le_bytes());
        out.extend_from_slice(&cd_size.to_le_bytes());
        out.extend_from_slice(&cd_offset.to_le_bytes());
        out.extend_from_slice(&0u16.to_le_bytes()); // comment len
        out
    }

    /// Encodes bytes as a single RFC 1951 fixed-Huffman Deflate block (supports literals + RLE).
    pub fn deflate_fixed_literals(data: &[u8]) -> Vec<u8> {
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1); // BFINAL = 1
        bw.write_bits(1, 2); // BTYPE = 01 (Fixed Huffman)
        for &b in data {
            if b <= 143 {
                bw.write_huffman_msb(0x30 + b as u32, 8);
            } else {
                bw.write_huffman_msb(0x190 + (b as u32 - 144), 9);
            }
        }
        // Symbol 256 (EOB): 7-bit code 0000000
        bw.write_huffman_msb(0, 7);
        bw.finish()
    }
}

#[cfg(test)]
mod tests {
    use super::test_helpers::*;
    use super::*;

    #[test]
    fn inflate_uncompressed_stored_block() {
        let payload = b"OpenEasy stored block payload 12345";
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1); // BFINAL
        bw.write_bits(0, 2); // BTYPE = 00 (stored)
        bw.align_byte();
        let len = payload.len() as u16;
        bw.write_raw_bytes(&len.to_le_bytes());
        bw.write_raw_bytes(&(!len).to_le_bytes());
        bw.write_raw_bytes(payload);
        let compressed = bw.finish();

        let decoded = inflate_raw(&compressed, Some(payload.len())).expect("stored inflate");
        assert_eq!(decoded, payload);
    }

    #[test]
    fn inflate_fixed_huffman_with_overlapping_lz77_rle() {
        // Encode "ABC" followed by length=9, distance=3 -> "ABCABCABCABC"
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1); // BFINAL
        bw.write_bits(1, 2); // BTYPE = 01 (fixed Huffman)
        for &b in b"ABC" {
            bw.write_huffman_msb(0x30 + b as u32, 8);
        }
        // Length 9 -> symbol 263 (257 + 6 -> base 9, 0 extra bits)
        // In fixed Huffman, 256..=279 are 7-bit codes 0000000..0010111 -> 263 is 7.
        bw.write_huffman_msb(263 - 256, 7);
        // Distance 3 -> symbol 2 (base 3, 0 extra bits), 5-bit fixed code = 00010.
        bw.write_huffman_msb(2, 5);
        // End of block (256)
        bw.write_huffman_msb(0, 7);

        let decoded = inflate_raw(&bw.finish(), None).expect("fixed inflate");
        assert_eq!(decoded, b"ABCABCABCABC");
    }

    #[test]
    fn inflate_dynamic_huffman_block_with_repeat_codes() {
        // Build a valid Dynamic Huffman block encoding "AAAABBBB" via literals + back-ref:
        // LitLen symbols (HLIT = 258):
        //   'A' (65): len 2 -> 00
        //   'B' (66): len 2 -> 01
        //   256 (EOB): len 2 -> 10
        //   257 (len=3): len 2 -> 11
        // Dist symbols (HDIST = 1):
        //   0 (dist=1): len 1 -> 0
        // Code-length alphabet (HCLEN = 18):
        //   sym 1 -> len 2 (00), sym 2 -> len 2 (01), sym 17 -> len 2 (10), sym 18 -> len 2 (11)
        let mut cl_lens = [0u8; 19];
        cl_lens[1] = 2;
        cl_lens[2] = 2;
        cl_lens[17] = 2;
        cl_lens[18] = 2;

        let mut bw = BitWriter::new();
        bw.write_bits(1, 1); // BFINAL
        bw.write_bits(2, 2); // BTYPE = 10 (Dynamic)
        bw.write_bits(1, 5); // HLIT = 258
        bw.write_bits(0, 5); // HDIST = 1
        bw.write_bits(14, 4); // HCLEN = 18

        for &sym_idx in CL_ORDER.iter().take(18) {
            bw.write_bits(cl_lens[sym_idx] as u32, 3);
        }
        // 65 zeros (0..65)
        bw.write_huffman_msb(0b11, 2);
        bw.write_bits(65 - 11, 7);
        // 65 ('A') -> len 2
        bw.write_huffman_msb(0b01, 2);
        // 66 ('B') -> len 2
        bw.write_huffman_msb(0b01, 2);
        // 189 zeros (67..256) = 138 + 51
        bw.write_huffman_msb(0b11, 2);
        bw.write_bits(127, 7);
        bw.write_huffman_msb(0b11, 2);
        bw.write_bits(51 - 11, 7);
        // 256 (EOB) -> len 2
        bw.write_huffman_msb(0b01, 2);
        // 257 (len=3) -> len 2
        bw.write_huffman_msb(0b01, 2);
        // dist 0 (dist=1) -> len 1 (sym 1 = code 00)
        bw.write_huffman_msb(0b00, 2);

        // Payload: 'A' (00), len=3 (11) dist=1 (0) -> "AAAA", 'B' (01), len=3 (11) dist=1 (0) -> "BBBB", EOB (10)
        bw.write_huffman_msb(0b00, 2);
        bw.write_huffman_msb(0b11, 2);
        bw.write_huffman_msb(0b0, 1);
        bw.write_huffman_msb(0b01, 2);
        bw.write_huffman_msb(0b11, 2);
        bw.write_huffman_msb(0b0, 1);
        bw.write_huffman_msb(0b10, 2);

        let decoded = inflate_raw(&bw.finish(), None).expect("dynamic inflate");
        assert_eq!(decoded, b"AAAABBBB");
    }

    #[test]
    fn zip_roundtrip_stored_and_deflate_and_nested() {
        let inner_text = b"Hello from nested classes.jar entry!";
        let inner_zip = build_zip(&[(
            "hello.txt",
            METHOD_DEFLATE,
            deflate_fixed_literals(inner_text),
            inner_text,
        )]);

        let manifest = b"<manifest package=\"com.example.demo\"/>";
        let outer_zip = build_zip(&[
            ("AndroidManifest.xml", METHOD_STORED, manifest.to_vec(), manifest),
            (
                "classes.jar",
                METHOD_DEFLATE,
                deflate_fixed_literals(&inner_zip),
                &inner_zip,
            ),
        ]);

        let outer = ZipArchive::from_bytes(&outer_zip).expect("parse outer zip");
        assert_eq!(outer.entries().len(), 2);
        let got_manifest = outer
            .read_entry_by_name("AndroidManifest.xml")
            .expect("read manifest")
            .expect("manifest exists");
        assert_eq!(got_manifest, manifest);

        let jar_bytes = outer
            .read_entry_by_name("classes.jar")
            .expect("read classes.jar")
            .expect("classes.jar exists");
        let inner = ZipArchive::from_bytes(&jar_bytes).expect("parse nested jar");
        let got_inner = inner
            .read_entry_by_name("hello.txt")
            .expect("read hello.txt")
            .expect("hello.txt exists");
        assert_eq!(got_inner, inner_text);
    }

    #[test]
    fn zip_rejects_empty_truncated_and_bad_eocd_buffers() {
        assert!(ZipArchive::from_bytes(&[]).is_err());
        assert!(ZipArchive::from_bytes(&[0u8; 21]).is_err());
        assert!(ZipArchive::from_bytes(&[0x50, 0x4B, 0x05, 0x06]).is_err());

        // Bad EOCD signature (22 bytes of 0xFF)
        assert!(ZipArchive::from_bytes(&[0xFF; 64]).is_err());

        // Valid ZIP truncated at EVERY prefix must return Err (never panic).
        let payload = b"truncated zip test payload";
        let valid = build_zip(&[(
            "a.txt",
            METHOD_DEFLATE,
            deflate_fixed_literals(payload),
            payload,
        )]);
        for cut in 0..valid.len() {
            let res = ZipArchive::from_bytes(&valid[..cut]);
            if let Ok(arc) = res {
                for entry in arc.entries() {
                    let _ = arc.read_entry(entry);
                }
            }
        }
    }

    #[test]
    fn zip_rejects_crc32_mismatch_and_unsupported_method_99() {
        let payload = b"integrity check payload";
        let mut bad_crc_zip = build_zip(&[("data.bin", METHOD_STORED, payload.to_vec(), payload)]);
        // Corrupt the first byte of the stored payload (after 30-byte LFH + 8-byte name "data.bin").
        let payload_offset = 30 + "data.bin".len();
        bad_crc_zip[payload_offset] ^= 0xFF;
        let arc = ZipArchive::from_bytes(&bad_crc_zip).expect("central directory still valid");
        let err = arc
            .read_entry_by_name("data.bin")
            .expect_err("must reject corrupted CRC-32");
        assert!(
            err.message.contains("CRC-32 mismatch"),
            "unexpected error: {}",
            err.message
        );

        // Unsupported compression method 99
        let method99_zip = build_zip(&[("secret.bin", 99, payload.to_vec(), payload)]);
        let arc99 = ZipArchive::from_bytes(&method99_zip).expect("central directory valid");
        let err99 = arc99
            .read_entry_by_name("secret.bin")
            .expect_err("must reject method 99");
        assert!(
            err99.message.contains("unsupported ZIP compression method 99"),
            "unexpected error: {}",
            err99.message
        );
    }

    #[test]
    fn zip_caps_huge_claimed_uncompressed_allocation_cleanly() {
        let payload = b"tiny";
        let mut zip = build_zip(&[(
            "bomb.bin",
            METHOD_DEFLATE,
            deflate_fixed_literals(payload),
            payload,
        )]);
        // Patch Central Directory uncompressed_size (offset 24 from CD header) to 0x7FFF_FFFF (~2 GiB).
        let cd_pos = zip
            .windows(4)
            .position(|w| w == SIG_CENTRAL_DIR_HEADER.to_le_bytes())
            .expect("cd header present");
        zip[cd_pos + 24..cd_pos + 28].copy_from_slice(&0x7FFF_FFFFu32.to_le_bytes());

        let arc = ZipArchive::from_bytes(&zip).expect("cd parses");
        let err = arc
            .read_entry_by_name("bomb.bin")
            .expect_err("must reject huge claimed uncompressed size without OOM");
        assert!(
            err.message.contains("exceeds safety cap"),
            "unexpected error: {}",
            err.message
        );

        // Also test direct inflate_raw with usize::MAX size_hint (must cap initial Vec capacity).
        let deflated = deflate_fixed_literals(payload);
        let inflated = inflate_raw(&deflated, Some(usize::MAX)).expect("inflate succeeds cleanly");
        assert_eq!(inflated, payload);
    }

    #[test]
    fn inflate_rejects_invalid_dynamic_huffman_trees_and_block_types() {
        // 1. Invalid block type 3 (BFINAL=1, BTYPE=11)
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(3, 2);
        assert!(inflate_raw(&bw.finish(), None).is_err());

        // 2. Dynamic block with HLIT > 286 (5 bits = 31 -> HLIT = 288)
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(2, 2);
        bw.write_bits(31, 5); // 257 + 31 = 288 > 286
        bw.write_bits(0, 5);
        bw.write_bits(0, 4);
        assert!(inflate_raw(&bw.finish(), None).is_err());

        // 3. Dynamic block with oversubscribed code-length Huffman tree (four 1-bit codes)
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(2, 2);
        bw.write_bits(0, 5); // HLIT = 257
        bw.write_bits(0, 5); // HDIST = 1
        bw.write_bits(0, 4); // HCLEN = 4
        for _ in 0..4 {
            bw.write_bits(1, 3); // 4 symbols all length 1 -> oversubscribed!
        }
        assert!(inflate_raw(&bw.finish(), None).is_err());

        // 4. Dynamic block with empty code-length Huffman tree (all 0 lengths)
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(2, 2);
        bw.write_bits(0, 5);
        bw.write_bits(0, 5);
        bw.write_bits(0, 4);
        for _ in 0..4 {
            bw.write_bits(0, 3);
        }
        assert!(inflate_raw(&bw.finish(), None).is_err());

        // 5. Repeat code 16 with no preceding length
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(2, 2);
        bw.write_bits(0, 5); // HLIT = 257
        bw.write_bits(0, 5); // HDIST = 1
        bw.write_bits(0, 4); // HCLEN = 4 (symbols 16, 17, 18, 0)
        bw.write_bits(1, 3); // sym 16 -> len 1 (code 0)
        bw.write_bits(0, 3);
        bw.write_bits(0, 3);
        bw.write_bits(0, 3);
        bw.write_huffman_msb(0, 1); // immediately emit sym 16!
        assert!(inflate_raw(&bw.finish(), None).is_err());

        // 6. Stored block with LEN/NLEN mismatch
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1);
        bw.write_bits(0, 2);
        bw.align_byte();
        bw.write_raw_bytes(&5u16.to_le_bytes());
        bw.write_raw_bytes(&5u16.to_le_bytes()); // should be !5
        assert!(inflate_raw(&bw.finish(), None).is_err());
    }

    #[test]
    fn inflate_rejects_lz77_distance_exceeding_output_buffer() {
        // Emit 2 literals "AB", then length=3 (sym 257 -> 7-bit code 0000001),
        // distance=5 (sym 4 -> 5-bit code 00100, extra bit 0 -> base 5 > output len 2!).
        let mut bw = BitWriter::new();
        bw.write_bits(1, 1); // BFINAL
        bw.write_bits(1, 2); // Fixed Huffman
        for &b in b"AB" {
            bw.write_huffman_msb(0x30 + b as u32, 8);
        }
        bw.write_huffman_msb(257 - 256, 7); // length 3
        bw.write_huffman_msb(4, 5); // dist sym 4 (base 5, 1 extra bit)
        bw.write_bits(0, 1);
        bw.write_huffman_msb(0, 7); // EOB

        let err = inflate_raw(&bw.finish(), None)
            .expect_err("must reject LZ77 distance > output buffer");
        assert!(
            err.message.contains("exceeds output window"),
            "unexpected error: {}",
            err.message
        );

        // Also reject distance=1 on completely empty output buffer
        let mut bw2 = BitWriter::new();
        bw2.write_bits(1, 1);
        bw2.write_bits(1, 2);
        bw2.write_huffman_msb(257 - 256, 7); // length 3
        bw2.write_huffman_msb(0, 5); // dist sym 0 (distance 1 > 0)
        bw2.write_huffman_msb(0, 7);
        assert!(inflate_raw(&bw2.finish(), None).is_err());
    }

    #[test]
    fn zip_and_deflate_deterministic_fuzz_never_panics() {
        let mut state: u64 = 0x9E37_79B9_7F4A_7C15;
        let mut next_byte = || -> u8 {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            (state & 0xFF) as u8
        };

        for case in 0..256 {
            let len = (case * 13) % 192;
            let buf: Vec<u8> = (0..len).map(|_| next_byte()).collect();
            let _ = inflate_raw(&buf, None);
            if let Ok(arc) = ZipArchive::from_bytes(&buf) {
                for entry in arc.entries() {
                    let _ = arc.read_entry(entry);
                }
            }
        }
    }
}
