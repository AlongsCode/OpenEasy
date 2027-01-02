//! Pure-Rust ZIP archive reader with RFC 1951 Deflate (Stored, Fixed & Dynamic Huffman)
//! and IEEE CRC-32 verification. Zero external dependencies.

mod inflate;

#[cfg(test)]
pub(crate) mod test_helpers;
#[cfg(test)]
mod tests;

pub use inflate::{crc32_ieee, inflate_raw};

use crate::model::BindgenError;

pub(crate) const SIG_LOCAL_FILE_HEADER: u32 = 0x0403_4b50;
pub(crate) const SIG_CENTRAL_DIR_HEADER: u32 = 0x0201_4b50;
pub(crate) const SIG_EOCD: u32 = 0x0605_4b50;
const SIG_ZIP64_EOCD_LOCATOR: u32 = 0x0706_4b50;
const SIG_ZIP64_EOCD: u32 = 0x0606_4b50;

pub(crate) const METHOD_STORED: u16 = 0;
pub(crate) const METHOD_DEFLATE: u16 = 8;

/// Upper bound on pre-allocated `Vec::with_capacity` hints from untrusted ZIP headers.
pub(crate) const MAX_INITIAL_ALLOC: usize = 4 * 1024 * 1024;
/// Upper bound on a single decompressed ZIP entry to prevent deflate/zip-bomb OOMs.
pub(crate) const MAX_INFLATE_OUTPUT: usize = 256 * 1024 * 1024;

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
