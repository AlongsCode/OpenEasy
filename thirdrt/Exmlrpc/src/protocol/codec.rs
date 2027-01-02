//! CRC32C 校验、ERPC 2.0 帧与控制载荷编解码以及 ERPC 1.0 兼容帧编解码。

use super::{
    AckStatus, ConnSettings, ControlCode, MsgType, ProtocolErrorCode, CRC_SIZE_V2,
    DEFAULT_FRAGMENT_SIZE, FLAG_ACK_REQUIRED, FLAG_FIN, HEADER_SIZE_V1, HEADER_SIZE_V2, MAGIC_V1,
    MAGIC_V2, MAX_FRAGMENT_SIZE, MAX_MESSAGE_SIZE, SETTING_ACK_TIMEOUT_MS,
    SETTING_DEDUP_WINDOW_MS, SETTING_MAX_FRAGMENT_SIZE, SETTING_MAX_INFLIGHT,
    SETTING_MAX_MESSAGE_SIZE, SETTING_MAX_RETRIES, SETTING_PING_INTERVAL_MS,
    SETTING_REQUEST_TIMEOUT_MS, SETTING_RETRY_BASE_DELAY_MS, SETTING_RETRY_MAX_DELAY_MS,
    VERSION_V2,
};

// ============================================================================
// CRC32C (Castagnoli, poly 0x82F63B78) — 与 go-erpc / kkmsecV2 逐字节一致
// ============================================================================

const CRC32C_TABLE: [u32; 256] = {
    let mut table = [0u32; 256];
    let mut i = 0usize;
    while i < 256 {
        let mut crc = i as u32;
        let mut bit = 0;
        while bit < 8 {
            if (crc & 1) != 0 {
                crc = (crc >> 1) ^ 0x82F6_3B78;
            } else {
                crc >>= 1;
            }
            bit += 1;
        }
        table[i] = crc;
        i += 1;
    }
    table
};

#[inline]
pub fn crc32c(data: &[u8]) -> u32 {
    let mut crc = 0xFFFF_FFFFu32;
    for &b in data {
        let idx = ((crc ^ (b as u32)) & 0xFF) as usize;
        crc = (crc >> 8) ^ CRC32C_TABLE[idx];
    }
    !crc
}

#[inline]
pub fn is_ascii_digits(bytes: &[u8], expected_len: usize) -> bool {
    bytes.len() == expected_len && bytes.iter().all(|b| b.is_ascii_digit())
}

#[inline]
pub fn format_msg_id_v2(seq: u64) -> String {
    let n = 10 + (seq % 99_999_990);
    format!("{n:08}")
}

#[inline]
pub fn format_msg_id_v1(seq: u64) -> String {
    let n = 10 + (seq % 9990);
    format!("{n:04}")
}

// ============================================================================
// ERPC 2.0 编码与控制帧载荷
// ============================================================================

pub fn encode_v2_frame(
    msg_type: MsgType,
    flags: u16,
    msg_id: &str,
    total_len: u64,
    seq: u32,
    payload: &[u8],
) -> Vec<u8> {
    let mut out = Vec::with_capacity(HEADER_SIZE_V2 + payload.len() + CRC_SIZE_V2);
    out.extend_from_slice(&MAGIC_V2);
    out.push(VERSION_V2);
    out.push(msg_type as u8);
    out.extend_from_slice(&flags.to_le_bytes());
    out.extend_from_slice(msg_id.as_bytes());
    out.extend_from_slice(&total_len.to_le_bytes());
    out.extend_from_slice(&seq.to_le_bytes());
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    out.extend_from_slice(payload);
    let crc = crc32c(&out);
    out.extend_from_slice(&crc.to_le_bytes());
    out
}

pub fn encode_v2_message(
    msg_type: MsgType,
    flags: u16,
    msg_id: &str,
    payload: &[u8],
    frag_size: usize,
) -> Result<Vec<u8>, &'static str> {
    if !is_ascii_digits(msg_id.as_bytes(), 8) {
        return Err("invalid v2 msg_id");
    }
    if payload.len() > MAX_MESSAGE_SIZE {
        return Err("v2 message too large");
    }
    let chunk_max = if frag_size == 0 || frag_size > MAX_FRAGMENT_SIZE {
        DEFAULT_FRAGMENT_SIZE
    } else {
        frag_size
    };
    let total_len = payload.len() as u64;
    if payload.is_empty() {
        let f = FLAG_FIN | (flags & FLAG_ACK_REQUIRED);
        return Ok(encode_v2_frame(msg_type, f, msg_id, 0, 0, &[]));
    }
    let chunk_count = (payload.len() + chunk_max - 1) / chunk_max;
    let mut wire = Vec::with_capacity(payload.len() + chunk_count * (HEADER_SIZE_V2 + CRC_SIZE_V2));
    for (idx, chunk) in payload.chunks(chunk_max).enumerate() {
        let is_last = idx + 1 == chunk_count;
        let f = if is_last {
            FLAG_FIN | (flags & FLAG_ACK_REQUIRED)
        } else {
            0
        };
        let frame = encode_v2_frame(msg_type, f, msg_id, total_len, idx as u32, chunk);
        wire.extend_from_slice(&frame);
    }
    Ok(wire)
}

pub fn encode_v2_control(msg_id: &str, code: ControlCode, body: &[u8]) -> Vec<u8> {
    let mut payload = Vec::with_capacity(2 + body.len());
    payload.extend_from_slice(&(code as u16).to_le_bytes());
    payload.extend_from_slice(body);
    encode_v2_frame(MsgType::Control, FLAG_FIN, msg_id, payload.len() as u64, 0, &payload)
}

pub fn encode_ctrl_hello(versions: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(1 + versions.len());
    out.push(versions.len() as u8);
    out.extend_from_slice(versions);
    out
}

pub fn decode_ctrl_hello(data: &[u8]) -> Option<Vec<u8>> {
    if data.is_empty() {
        return None;
    }
    let n = data[0] as usize;
    if n == 0 || data.len() != 1 + n || data[1..].contains(&0) {
        return None;
    }
    Some(data[1..].to_vec())
}

pub fn encode_ctrl_ack(msg_id: &str, status: AckStatus) -> Vec<u8> {
    let mut out = Vec::with_capacity(9);
    out.extend_from_slice(msg_id.as_bytes());
    out.push(status as u8);
    out
}

pub fn decode_ctrl_ack(data: &[u8]) -> Option<(String, u8)> {
    if data.len() != 9 || !is_ascii_digits(&data[..8], 8) {
        return None;
    }
    Some((String::from_utf8_lossy(&data[..8]).into_owned(), data[8]))
}

pub fn encode_ctrl_protocol_error(code: ProtocolErrorCode, reason: &str) -> Vec<u8> {
    let r = &reason.as_bytes()[..reason.len().min(u16::MAX as usize)];
    let mut out = Vec::with_capacity(4 + r.len());
    out.extend_from_slice(&(code as u16).to_le_bytes());
    out.extend_from_slice(&(r.len() as u16).to_le_bytes());
    out.extend_from_slice(r);
    out
}

pub fn encode_ctrl_close(reason: &str) -> Vec<u8> {
    let r = &reason.as_bytes()[..reason.len().min(u16::MAX as usize)];
    let mut out = Vec::with_capacity(2 + r.len());
    out.extend_from_slice(&(r.len() as u16).to_le_bytes());
    out.extend_from_slice(r);
    out
}

pub fn encode_ctrl_goaway(retry_after_ms: u32, reason: &str) -> Vec<u8> {
    let r = &reason.as_bytes()[..reason.len().min(u16::MAX as usize)];
    let mut out = Vec::with_capacity(6 + r.len());
    out.extend_from_slice(&retry_after_ms.to_le_bytes());
    out.extend_from_slice(&(r.len() as u16).to_le_bytes());
    out.extend_from_slice(r);
    out
}

pub fn encode_ctrl_settings(s: &ConnSettings) -> Vec<u8> {
    let entries: [(u16, u32); 10] = [
        (SETTING_MAX_FRAGMENT_SIZE, s.max_fragment_size),
        (SETTING_MAX_MESSAGE_SIZE, s.max_message_size),
        (SETTING_MAX_INFLIGHT, s.max_inflight),
        (SETTING_PING_INTERVAL_MS, s.ping_interval_ms),
        (SETTING_REQUEST_TIMEOUT_MS, s.request_timeout_ms),
        (SETTING_ACK_TIMEOUT_MS, s.ack_timeout_ms),
        (SETTING_DEDUP_WINDOW_MS, s.dedup_window_ms),
        (SETTING_MAX_RETRIES, s.max_retries),
        (SETTING_RETRY_BASE_DELAY_MS, s.retry_base_delay_ms),
        (SETTING_RETRY_MAX_DELAY_MS, s.retry_max_delay_ms),
    ];
    let mut out = Vec::with_capacity(2 + entries.len() * 6);
    out.extend_from_slice(&(entries.len() as u16).to_le_bytes());
    for (id, val) in entries {
        out.extend_from_slice(&id.to_le_bytes());
        out.extend_from_slice(&val.to_le_bytes());
    }
    out
}

pub fn decode_ctrl_settings(data: &[u8]) -> Option<ConnSettings> {
    if data.len() < 2 {
        return None;
    }
    let count = u16::from_le_bytes([data[0], data[1]]) as usize;
    if data.len() != 2 + count * 6 {
        return None;
    }
    let mut s = ConnSettings::default();
    for i in 0..count {
        let off = 2 + i * 6;
        let id = u16::from_le_bytes([data[off], data[off + 1]]);
        let val = u32::from_le_bytes([data[off + 2], data[off + 3], data[off + 4], data[off + 5]]);
        match id {
            SETTING_MAX_FRAGMENT_SIZE => s.max_fragment_size = val,
            SETTING_MAX_MESSAGE_SIZE => s.max_message_size = val,
            SETTING_MAX_INFLIGHT => s.max_inflight = val,
            SETTING_PING_INTERVAL_MS => s.ping_interval_ms = val,
            SETTING_REQUEST_TIMEOUT_MS => s.request_timeout_ms = val,
            SETTING_ACK_TIMEOUT_MS => s.ack_timeout_ms = val,
            SETTING_DEDUP_WINDOW_MS => s.dedup_window_ms = val,
            SETTING_MAX_RETRIES => s.max_retries = val,
            SETTING_RETRY_BASE_DELAY_MS => s.retry_base_delay_ms = val,
            SETTING_RETRY_MAX_DELAY_MS => s.retry_max_delay_ms = val,
            _ => {}
        }
    }
    Some(s.normalize())
}

// ============================================================================
// ERPC 1.0 兼容编码（EMSG + <MsgXXXX>N</MsgXXXX>）
// ============================================================================

pub fn encode_v1_message(
    msg_id: &str,
    payload: &[u8],
    frag_size: usize,
) -> Result<Vec<u8>, &'static str> {
    if !is_ascii_digits(msg_id.as_bytes(), 4) {
        return Err("invalid v1 msg_id");
    }
    let xml_head = format!("<Msg{msg_id}>{}</Msg{msg_id}>", payload.len());
    let mut logical = Vec::with_capacity(xml_head.len() + payload.len());
    logical.extend_from_slice(xml_head.as_bytes());
    logical.extend_from_slice(payload);
    if logical.len() > MAX_MESSAGE_SIZE {
        return Err("v1 message too large");
    }
    let chunk_max = if frag_size == 0 || frag_size > MAX_FRAGMENT_SIZE {
        DEFAULT_FRAGMENT_SIZE
    } else {
        frag_size
    };
    let total_len = logical.len() as u32;
    let chunk_count = (logical.len() + chunk_max - 1) / chunk_max;
    let mut wire = Vec::with_capacity(logical.len() + chunk_count * HEADER_SIZE_V1);
    for (seq, chunk) in logical.chunks(chunk_max).enumerate() {
        wire.extend_from_slice(&MAGIC_V1);
        wire.extend_from_slice(msg_id.as_bytes());
        wire.extend_from_slice(&total_len.to_le_bytes());
        wire.extend_from_slice(&(seq as u32).to_le_bytes());
        wire.extend_from_slice(&(chunk.len() as u32).to_le_bytes());
        wire.extend_from_slice(chunk);
    }
    Ok(wire)
}

pub fn encode_v1_close() -> Vec<u8> {
    encode_v1_message("0000", &[], DEFAULT_FRAGMENT_SIZE).unwrap_or_default()
}

pub fn encode_v1_cancel(target_msg_id: &str) -> Option<Vec<u8>> {
    if !is_ascii_digits(target_msg_id.as_bytes(), 4) {
        return None;
    }
    encode_v1_message("0001", target_msg_id.as_bytes(), DEFAULT_FRAGMENT_SIZE).ok()
}

pub(super) fn unwrap_v1_logical(msg_id: &str, raw: &[u8]) -> Result<Vec<u8>, &'static str> {
    let start_tag = format!("<Msg{msg_id}>");
    if !raw.starts_with(start_tag.as_bytes()) {
        // 兼容 V1-Doc 裸负载对端（若没有 XML 包装直接放行仅在明显非 XML 时不误判，标准 V1 均有 <Msg）
        return Err("v1 logical frame missing <MsgXXXX> tag");
    }
    let rest = &raw[start_tag.len()..];
    let end_tag = format!("</Msg{msg_id}>");
    let end_bytes = end_tag.as_bytes();
    let idx = rest
        .windows(end_bytes.len())
        .position(|w| w == end_bytes)
        .ok_or("v1 logical frame missing </MsgXXXX> tag")?;
    let len_str = std::str::from_utf8(&rest[..idx]).map_err(|_| "invalid v1 length utf8")?;
    let declared: usize = len_str.parse().map_err(|_| "invalid v1 length int")?;
    if declared > MAX_MESSAGE_SIZE {
        return Err("v1 logical payload exceeds max size");
    }
    let body = &rest[idx + end_bytes.len()..];
    if body.len() != declared {
        return Err("v1 logical payload length mismatch");
    }
    Ok(body.to_vec())
}
