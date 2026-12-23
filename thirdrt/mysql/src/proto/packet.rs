//! MySQL wire protocol packet framing, length-encoded codecs, and column/row parsers.

use std::io::{self, Read, Write};

pub const MAX_PACKET_LEN: usize = 0x00FF_FFFF;

// Capability flags
pub const CLIENT_LONG_PASSWORD: u32 = 0x0000_0001;
pub const CLIENT_LONG_FLAG: u32 = 0x0000_0004;
pub const CLIENT_CONNECT_WITH_DB: u32 = 0x0000_0008;
pub const CLIENT_PROTOCOL_41: u32 = 0x0000_0200;
pub const CLIENT_TRANSACTIONS: u32 = 0x0000_2000;
pub const CLIENT_SECURE_CONNECTION: u32 = 0x0000_8000;
pub const CLIENT_PLUGIN_AUTH: u32 = 0x0008_0000;
pub const CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA: u32 = 0x0020_0000;
pub const CLIENT_DEPRECATE_EOF: u32 = 0x0100_0000;

// Server status flags
pub const SERVER_MORE_RESULTS_EXISTS: u16 = 0x0008;

// Command bytes
pub const COM_QUIT: u8 = 0x01;
pub const COM_INIT_DB: u8 = 0x02;
pub const COM_QUERY: u8 = 0x03;
pub const COM_SHUTDOWN: u8 = 0x08;
pub const COM_STATISTICS: u8 = 0x09;

#[derive(Clone, Debug)]
pub struct ColumnDef {
    pub name: String,
    pub org_name: String,
    pub table: String,
    pub schema: String,
    pub charset: u16,
    pub column_length: u32,
    pub column_type: u8,
    pub flags: u16,
    pub decimals: u8,
}

#[derive(Clone, Debug)]
pub struct OkPacket {
    pub affected_rows: u64,
    pub last_insert_id: u64,
    pub status_flags: u16,
    pub warnings: u16,
}

#[derive(Clone, Debug)]
pub struct ErrPacket {
    pub code: u16,
    pub sql_state: String,
    pub message: String,
}

#[derive(Clone, Debug)]
pub struct EofPacket {
    pub warnings: u16,
    pub status_flags: u16,
}

/// Reads one logical MySQL packet (reassembling >=16 MiB split packets).
/// Returns `(payload, next_seq_id)`.
pub fn read_packet<R: Read>(reader: &mut R) -> io::Result<(Vec<u8>, u8)> {
    let mut payload = Vec::new();
    let mut last_seq: u8;
    loop {
        let mut hdr = [0u8; 4];
        reader.read_exact(&mut hdr)?;
        let len = (hdr[0] as usize) | ((hdr[1] as usize) << 8) | ((hdr[2] as usize) << 16);
        last_seq = hdr[3];
        let old_len = payload.len();
        payload.resize(old_len + len, 0);
        if len > 0 {
            reader.read_exact(&mut payload[old_len..])?;
        }
        if len < MAX_PACKET_LEN {
            break;
        }
    }
    Ok((payload, last_seq.wrapping_add(1)))
}

/// Writes one logical MySQL packet (splitting >=16 MiB payloads cleanly).
/// Returns the next sequence id after the last chunk.
pub fn write_packet<W: Write>(writer: &mut W, payload: &[u8], mut seq: u8) -> io::Result<u8> {
    let mut offset = 0usize;
    loop {
        let remaining = payload.len() - offset;
        let chunk_len = remaining.min(MAX_PACKET_LEN);
        let hdr = [
            (chunk_len & 0xFF) as u8,
            ((chunk_len >> 8) & 0xFF) as u8,
            ((chunk_len >> 16) & 0xFF) as u8,
            seq,
        ];
        writer.write_all(&hdr)?;
        if chunk_len > 0 {
            writer.write_all(&payload[offset..offset + chunk_len])?;
        }
        seq = seq.wrapping_add(1);
        offset += chunk_len;
        if chunk_len < MAX_PACKET_LEN {
            break;
        }
    }
    writer.flush()?;
    Ok(seq)
}

/// Cursor reader over a MySQL packet payload.
pub struct Cursor<'a> {
    buf: &'a [u8],
    pos: usize,
}

impl<'a> Cursor<'a> {
    pub fn new(buf: &'a [u8]) -> Self {
        Self { buf, pos: 0 }
    }

    pub fn remaining(&self) -> usize {
        self.buf.len().saturating_sub(self.pos)
    }

    pub fn rest(&self) -> &'a [u8] {
        &self.buf[self.pos..]
    }

    pub fn read_u8(&mut self) -> Option<u8> {
        if self.pos < self.buf.len() {
            let v = self.buf[self.pos];
            self.pos += 1;
            Some(v)
        } else {
            None
        }
    }

    pub fn read_u16_le(&mut self) -> Option<u16> {
        let s = self.read_bytes(2)?;
        Some(u16::from_le_bytes([s[0], s[1]]))
    }

    pub fn read_u32_le(&mut self) -> Option<u32> {
        let s = self.read_bytes(4)?;
        Some(u32::from_le_bytes([s[0], s[1], s[2], s[3]]))
    }

    pub fn read_bytes(&mut self, n: usize) -> Option<&'a [u8]> {
        if self.pos.checked_add(n)? <= self.buf.len() {
            let s = &self.buf[self.pos..self.pos + n];
            self.pos += n;
            Some(s)
        } else {
            None
        }
    }

    pub fn skip(&mut self, n: usize) -> Option<()> {
        self.read_bytes(n).map(|_| ())
    }

    pub fn read_nul_bytes(&mut self) -> Option<&'a [u8]> {
        let start = self.pos;
        while self.pos < self.buf.len() {
            if self.buf[self.pos] == 0 {
                let slice = &self.buf[start..self.pos];
                self.pos += 1;
                return Some(slice);
            }
            self.pos += 1;
        }
        None
    }

    pub fn read_nul_string(&mut self) -> Option<String> {
        let b = self.read_nul_bytes()?;
        Some(String::from_utf8_lossy(b).into_owned())
    }

    pub fn read_lenenc_int(&mut self) -> Option<u64> {
        let first = self.read_u8()?;
        match first {
            0..=0xFA => Some(first as u64),
            0xFC => self.read_u16_le().map(|v| v as u64),
            0xFD => {
                let s = self.read_bytes(3)?;
                Some((s[0] as u64) | ((s[1] as u64) << 8) | ((s[2] as u64) << 16))
            }
            0xFE => {
                let s = self.read_bytes(8)?;
                Some(u64::from_le_bytes([
                    s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7],
                ]))
            }
            _ => None,
        }
    }

    pub fn read_lenenc_bytes(&mut self) -> Option<&'a [u8]> {
        let len = self.read_lenenc_int()? as usize;
        self.read_bytes(len)
    }

    pub fn read_lenenc_string(&mut self) -> Option<String> {
        let b = self.read_lenenc_bytes()?;
        Some(String::from_utf8_lossy(b).into_owned())
    }

    /// Reads one cell in a text-protocol resultset row (`0xFB` => `None`).
    pub fn read_text_cell(&mut self) -> Option<Option<Vec<u8>>> {
        let first = *self.buf.get(self.pos)?;
        if first == 0xFB {
            self.pos += 1;
            return Some(None);
        }
        let bytes = self.read_lenenc_bytes()?;
        Some(Some(bytes.to_vec()))
    }
}

pub fn write_lenenc_int(out: &mut Vec<u8>, v: u64) {
    if v < 0xFB {
        out.push(v as u8);
    } else if v <= 0xFFFF {
        out.push(0xFC);
        out.extend_from_slice(&(v as u16).to_le_bytes());
    } else if v <= 0xFF_FFFF {
        out.push(0xFD);
        out.push((v & 0xFF) as u8);
        out.push(((v >> 8) & 0xFF) as u8);
        out.push(((v >> 16) & 0xFF) as u8);
    } else {
        out.push(0xFE);
        out.extend_from_slice(&v.to_le_bytes());
    }
}

pub fn parse_ok_packet(payload: &[u8]) -> Option<OkPacket> {
    let mut c = Cursor::new(payload);
    let header = c.read_u8()?;
    if header != 0x00 && header != 0xFE {
        return None;
    }
    let affected_rows = c.read_lenenc_int()?;
    let last_insert_id = c.read_lenenc_int()?;
    let status_flags = c.read_u16_le().unwrap_or(0);
    let warnings = c.read_u16_le().unwrap_or(0);
    Some(OkPacket {
        affected_rows,
        last_insert_id,
        status_flags,
        warnings,
    })
}

pub fn parse_err_packet(payload: &[u8]) -> Option<ErrPacket> {
    let mut c = Cursor::new(payload);
    if c.read_u8()? != 0xFF {
        return None;
    }
    let code = c.read_u16_le().unwrap_or(0);
    let mut sql_state = String::new();
    if c.rest().first() == Some(&b'#') && c.remaining() >= 6 {
        c.skip(1)?;
        if let Some(st) = c.read_bytes(5) {
            sql_state = String::from_utf8_lossy(st).into_owned();
        }
    }
    let message = String::from_utf8_lossy(c.rest()).into_owned();
    Some(ErrPacket {
        code,
        sql_state,
        message,
    })
}

pub fn parse_eof_packet(payload: &[u8]) -> Option<EofPacket> {
    if payload.first() != Some(&0xFE) || payload.len() >= 9 {
        return None;
    }
    let mut c = Cursor::new(payload);
    c.skip(1)?;
    let warnings = c.read_u16_le().unwrap_or(0);
    let status_flags = c.read_u16_le().unwrap_or(0);
    Some(EofPacket {
        warnings,
        status_flags,
    })
}

pub fn parse_column_def(payload: &[u8]) -> Option<ColumnDef> {
    let mut c = Cursor::new(payload);
    let _catalog = c.read_lenenc_bytes()?;
    let schema = c.read_lenenc_string()?;
    let table = c.read_lenenc_string()?;
    let _org_table = c.read_lenenc_bytes()?;
    let name = c.read_lenenc_string()?;
    let org_name = c.read_lenenc_string()?;
    let _fixed_len = c.read_lenenc_int()?; // 0x0c
    let charset = c.read_u16_le()?;
    let column_length = c.read_u32_le()?;
    let column_type = c.read_u8()?;
    let flags = c.read_u16_le()?;
    let decimals = c.read_u8()?;
    Some(ColumnDef {
        name,
        org_name,
        table,
        schema,
        charset,
        column_length,
        column_type,
        flags,
        decimals,
    })
}
