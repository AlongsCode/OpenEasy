//! ERPC 2.0（`ERPC` + 32B 头 + `CRC32C`）与 ERPC 1.0（`EMSG` + 20B 头）编解码。

use std::collections::{HashMap, VecDeque};
use std::time::{Duration, Instant};

pub const MAGIC_V1: [u8; 4] = *b"EMSG";
pub const MAGIC_V2: [u8; 4] = *b"ERPC";
pub const VERSION_V1: u8 = 0x01;
pub const VERSION_V2: u8 = 0x02;

pub const HEADER_SIZE_V1: usize = 20;
pub const HEADER_SIZE_V2: usize = 32;
pub const CRC_SIZE_V2: usize = 4;

pub const DEFAULT_FRAGMENT_SIZE: usize = 8192;
pub const MAX_FRAGMENT_SIZE: usize = 1024 * 1024; // 1 MiB
pub const MAX_MESSAGE_SIZE: usize = 64 * 1024 * 1024; // 64 MiB
pub const MAX_INFLIGHT_MESSAGES: usize = 256;
pub const REASSEMBLY_TIMEOUT_MS: u64 = 30_000;
pub const RESYNC_WINDOW: usize = 64 * 1024;

pub const FLAG_FIN: u16 = 0x0001;
pub const FLAG_ACK_REQUIRED: u16 = 0x0002;
pub const FLAGS_KNOWN_MASK: u16 = FLAG_FIN | FLAG_ACK_REQUIRED;

pub const SETTING_MAX_FRAGMENT_SIZE: u16 = 0x0001;
pub const SETTING_MAX_MESSAGE_SIZE: u16 = 0x0002;
pub const SETTING_MAX_INFLIGHT: u16 = 0x0003;
pub const SETTING_PING_INTERVAL_MS: u16 = 0x0004;
pub const SETTING_REQUEST_TIMEOUT_MS: u16 = 0x0005;
pub const SETTING_ACK_TIMEOUT_MS: u16 = 0x0006;
pub const SETTING_DEDUP_WINDOW_MS: u16 = 0x0007;
pub const SETTING_MAX_RETRIES: u16 = 0x0008;
pub const SETTING_RETRY_BASE_DELAY_MS: u16 = 0x0009;
pub const SETTING_RETRY_MAX_DELAY_MS: u16 = 0x000A;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum MsgType {
    Control = 0x00,
    Request = 0x01,
    Response = 0x02,
    Event = 0x03,
}

impl MsgType {
    pub fn from_u8(v: u8) -> Option<Self> {
        match v {
            0x00 => Some(Self::Control),
            0x01 => Some(Self::Request),
            0x02 => Some(Self::Response),
            0x03 => Some(Self::Event),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u16)]
pub enum ControlCode {
    Hello = 0x0001,
    Ping = 0x0002,
    Pong = 0x0003,
    Ack = 0x0004,
    ProtocolError = 0x0005,
    Close = 0x0006,
    GoAway = 0x0007,
    Cancel = 0x0008,
    Settings = 0x0009,
}

impl ControlCode {
    pub fn from_u16(v: u16) -> Option<Self> {
        match v {
            0x0001 => Some(Self::Hello),
            0x0002 => Some(Self::Ping),
            0x0003 => Some(Self::Pong),
            0x0004 => Some(Self::Ack),
            0x0005 => Some(Self::ProtocolError),
            0x0006 => Some(Self::Close),
            0x0007 => Some(Self::GoAway),
            0x0008 => Some(Self::Cancel),
            0x0009 => Some(Self::Settings),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum AckStatus {
    Ok = 0x00,
    Error = 0x01,
    Rejected = 0x02,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u16)]
pub enum ProtocolErrorCode {
    InvalidMagic = 0x0001,
    UnsupportedVersion = 0x0002,
    BadFrame = 0x0003,
    CrcMismatch = 0x0004,
    SeqMismatch = 0x0005,
    MessageTooLarge = 0x0006,
    ReassemblyTimeout = 0x0007,
    InflightLimit = 0x0008,
    DuplicateMsgId = 0x0009,
    StreamCancelled = 0x000A,
    InternalError = 0x000B,
    ShuttingDown = 0x000C,
    RetryableError = 0x000D,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ConnSettings {
    pub max_fragment_size: u32,
    pub max_message_size: u32,
    pub max_inflight: u32,
    pub ping_interval_ms: u32,
    pub request_timeout_ms: u32,
    pub ack_timeout_ms: u32,
    pub dedup_window_ms: u32,
    pub max_retries: u32,
    pub retry_base_delay_ms: u32,
    pub retry_max_delay_ms: u32,
}

impl Default for ConnSettings {
    fn default() -> Self {
        Self {
            max_fragment_size: MAX_FRAGMENT_SIZE as u32,
            max_message_size: MAX_MESSAGE_SIZE as u32,
            max_inflight: MAX_INFLIGHT_MESSAGES as u32,
            ping_interval_ms: 30_000,
            request_timeout_ms: 30_000,
            ack_timeout_ms: 5_000,
            dedup_window_ms: 60_000,
            max_retries: 3,
            retry_base_delay_ms: 100,
            retry_max_delay_ms: 5_000,
        }
    }
}

impl ConnSettings {
    pub fn normalize(mut self) -> Self {
        let d = Self::default();
        if self.max_fragment_size == 0 || self.max_fragment_size > d.max_fragment_size {
            self.max_fragment_size = d.max_fragment_size;
        }
        if self.max_message_size == 0 || self.max_message_size > d.max_message_size {
            self.max_message_size = d.max_message_size;
        }
        if self.max_inflight == 0 {
            self.max_inflight = d.max_inflight;
        }
        if self.ping_interval_ms == 0 {
            self.ping_interval_ms = d.ping_interval_ms;
        }
        if self.request_timeout_ms == 0 {
            self.request_timeout_ms = d.request_timeout_ms;
        }
        if self.ack_timeout_ms == 0 {
            self.ack_timeout_ms = d.ack_timeout_ms;
        }
        if self.dedup_window_ms == 0 {
            self.dedup_window_ms = d.dedup_window_ms;
        }
        if self.retry_base_delay_ms == 0 {
            self.retry_base_delay_ms = d.retry_base_delay_ms;
        }
        if self.retry_max_delay_ms == 0 {
            self.retry_max_delay_ms = d.retry_max_delay_ms;
        }
        self
    }

    pub fn merge_peer(&self, peer: &Self) -> Self {
        Self {
            max_fragment_size: self.max_fragment_size.min(peer.max_fragment_size).max(512),
            max_message_size: self.max_message_size.min(peer.max_message_size).max(1024),
            max_inflight: self.max_inflight.min(peer.max_inflight).max(1),
            ping_interval_ms: self.ping_interval_ms.max(peer.ping_interval_ms),
            request_timeout_ms: self.request_timeout_ms.max(peer.request_timeout_ms),
            ack_timeout_ms: self.ack_timeout_ms.max(peer.ack_timeout_ms),
            dedup_window_ms: self.dedup_window_ms.max(peer.dedup_window_ms),
            max_retries: self.max_retries.min(peer.max_retries),
            retry_base_delay_ms: self.retry_base_delay_ms.max(peer.retry_base_delay_ms),
            retry_max_delay_ms: self.retry_max_delay_ms.max(peer.retry_max_delay_ms),
        }
    }
}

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

fn unwrap_v1_logical(msg_id: &str, raw: &[u8]) -> Result<Vec<u8>, &'static str> {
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

// ============================================================================
// 流式解析与重组器（自动同时识别 V1 EMSG 与 V2 ERPC）
// ============================================================================

#[derive(Debug, Clone)]
pub struct DecodedMessage {
    pub version: u8,
    pub msg_type: MsgType,
    pub flags: u16,
    pub msg_id: String,
    pub payload: Vec<u8>,
}

#[derive(Debug, Clone)]
pub enum ParseEvent {
    Message(DecodedMessage),
    ProtocolError {
        code: ProtocolErrorCode,
        reason: String,
        fatal: bool,
    },
}

struct ReassemblyEntry {
    version: u8,
    msg_type: MsgType,
    total_len: usize,
    next_seq: u32,
    buf: Vec<u8>,
    created_at: Instant,
}

pub struct StreamParser {
    buf: Vec<u8>,
    allow_v1: bool,
    max_fragment_size: usize,
    max_message_size: usize,
    max_inflight: usize,
    reassembly: HashMap<String, ReassemblyEntry>,
    order: VecDeque<String>,
    detected_version: Option<u8>,
}

impl StreamParser {
    pub fn new(allow_v1: bool) -> Self {
        Self {
            buf: Vec::with_capacity(16 * 1024),
            allow_v1,
            max_fragment_size: MAX_FRAGMENT_SIZE,
            max_message_size: MAX_MESSAGE_SIZE,
            max_inflight: MAX_INFLIGHT_MESSAGES,
            reassembly: HashMap::new(),
            order: VecDeque::new(),
            detected_version: None,
        }
    }

    pub fn detected_version(&self) -> Option<u8> {
        self.detected_version
    }

    pub fn apply_settings(&mut self, s: &ConnSettings) {
        self.max_fragment_size = (s.max_fragment_size as usize).clamp(512, MAX_FRAGMENT_SIZE);
        self.max_message_size = (s.max_message_size as usize).clamp(1024, MAX_MESSAGE_SIZE);
        self.max_inflight = (s.max_inflight as usize).clamp(1, MAX_INFLIGHT_MESSAGES);
    }

    pub fn expire_stale(&mut self, out: &mut Vec<ParseEvent>) {
        let now = Instant::now();
        let timeout = Duration::from_millis(REASSEMBLY_TIMEOUT_MS);
        let expired: Vec<String> = self
            .reassembly
            .iter()
            .filter(|(_, e)| now.saturating_duration_since(e.created_at) >= timeout)
            .map(|(k, _)| k.clone())
            .collect();
        for key in expired {
            self.reassembly.remove(&key);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::ReassemblyTimeout,
                reason: format!("reassembly timeout for msg {key}"),
                fatal: false,
            });
        }
    }

    pub fn feed(&mut self, data: &[u8], out: &mut Vec<ParseEvent>) {
        self.buf.extend_from_slice(data);
        loop {
            if self.buf.len() < 4 {
                break;
            }
            let magic = [self.buf[0], self.buf[1], self.buf[2], self.buf[3]];
            if magic == MAGIC_V2 {
                if !self.step_v2(out) {
                    break;
                }
            } else if magic == MAGIC_V1 && self.allow_v1 {
                if !self.step_v1(out) {
                    break;
                }
            } else {
                // 扫描 RESYNC_WINDOW 尝试重同步到下一个合法 Magic
                let scan_limit = self.buf.len().min(RESYNC_WINDOW);
                let mut found = None;
                for i in 1..scan_limit.saturating_sub(3) {
                    let m = &self.buf[i..i + 4];
                    if m == MAGIC_V2 || (self.allow_v1 && m == MAGIC_V1) {
                        found = Some(i);
                        break;
                    }
                }
                if let Some(pos) = found {
                    self.buf.drain(..pos);
                    out.push(ParseEvent::ProtocolError {
                        code: ProtocolErrorCode::InvalidMagic,
                        reason: format!("resynced after skipping {pos} invalid bytes"),
                        fatal: false,
                    });
                } else if self.buf.len() >= RESYNC_WINDOW {
                    self.buf.clear();
                    out.push(ParseEvent::ProtocolError {
                        code: ProtocolErrorCode::InvalidMagic,
                        reason: "no valid ERPC/EMSG magic within resync window".into(),
                        fatal: true,
                    });
                    break;
                } else {
                    // 等待更多字节，保留尾部最多 3 字节以防 Magic 跨包，但若首字节已坏且已积累过多则继续等
                    if self.detected_version == Some(VERSION_V1) {
                        self.buf.clear();
                        out.push(ParseEvent::ProtocolError {
                            code: ProtocolErrorCode::InvalidMagic,
                            reason: "invalid v1 magic".into(),
                            fatal: true,
                        });
                        break;
                    }
                    // 等更多字节以便扫描到下一个 Magic
                    break;
                }
            }
        }
    }

    fn step_v2(&mut self, out: &mut Vec<ParseEvent>) -> bool {
        if self.buf.len() < HEADER_SIZE_V2 {
            return false;
        }
        let version = self.buf[4];
        if version != VERSION_V2 {
            self.buf.drain(..4);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::UnsupportedVersion,
                reason: format!("unsupported erpc version {version}"),
                fatal: true,
            });
            return false;
        }
        let Some(msg_type) = MsgType::from_u8(self.buf[5]) else {
            self.buf.drain(..1);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "invalid v2 message type".into(),
                fatal: false,
            });
            return true;
        };
        let flags = u16::from_le_bytes([self.buf[6], self.buf[7]]);
        if (flags & !FLAGS_KNOWN_MASK) != 0 {
            self.buf.drain(..1);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "reserved v2 flags set".into(),
                fatal: false,
            });
            return true;
        }
        if !is_ascii_digits(&self.buf[8..16], 8) {
            self.buf.drain(..1);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "invalid v2 msg id".into(),
                fatal: false,
            });
            return true;
        }
        let msg_id = String::from_utf8_lossy(&self.buf[8..16]).into_owned();
        let total_len = u64::from_le_bytes(self.buf[16..24].try_into().unwrap());
        let seq = u32::from_le_bytes(self.buf[24..28].try_into().unwrap());
        let frag_len = u32::from_le_bytes(self.buf[28..32].try_into().unwrap()) as usize;

        if total_len > self.max_message_size as u64 {
            self.buf.clear();
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::MessageTooLarge,
                reason: "v2 message exceeds max size".into(),
                fatal: true,
            });
            return false;
        }
        if frag_len > self.max_fragment_size || (frag_len as u64) > total_len {
            self.buf.drain(..1);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "invalid v2 fragment length".into(),
                fatal: false,
            });
            return true;
        }

        let frame_len = HEADER_SIZE_V2 + frag_len + CRC_SIZE_V2;
        if self.buf.len() < frame_len {
            return false;
        }

        let body_end = HEADER_SIZE_V2 + frag_len;
        let expected_crc = crc32c(&self.buf[..body_end]);
        let actual_crc = u32::from_le_bytes(self.buf[body_end..frame_len].try_into().unwrap());
        if actual_crc != expected_crc {
            // CRC 损坏：丢弃首字节并尝试重新同步
            self.buf.drain(..1);
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::CrcMismatch,
                reason: "v2 crc32c mismatch".into(),
                fatal: false,
            });
            return true;
        }

        let frag_payload = self.buf[HEADER_SIZE_V2..body_end].to_vec();
        self.buf.drain(..frame_len);
        self.detected_version = Some(VERSION_V2);

        let is_fin = (flags & FLAG_FIN) != 0;
        let total_usize = total_len as usize;

        // 单帧完整消息快路径（99% RPC 场景零 HashMap 操作）
        if seq == 0 && is_fin {
            if self.reassembly.contains_key(&msg_id) {
                self.reassembly.remove(&msg_id);
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::DuplicateMsgId,
                    reason: format!("duplicate inflight msg_id {msg_id}"),
                    fatal: false,
                });
                return true;
            }
            if frag_payload.len() != total_usize {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::BadFrame,
                    reason: "v2 fin length mismatch".into(),
                    fatal: false,
                });
                return true;
            }
            out.push(ParseEvent::Message(DecodedMessage {
                version: VERSION_V2,
                msg_type,
                flags,
                msg_id,
                payload: frag_payload,
            }));
            return true;
        }

        self.reassemble_v2(msg_id, msg_type, flags, total_usize, seq, frag_payload, is_fin, out);
        true
    }

    #[allow(clippy::too_many_arguments)]
    fn reassemble_v2(
        &mut self,
        msg_id: String,
        msg_type: MsgType,
        flags: u16,
        total_len: usize,
        seq: u32,
        frag: Vec<u8>,
        is_fin: bool,
        out: &mut Vec<ParseEvent>,
    ) {
        if seq == 0 {
            if self.reassembly.contains_key(&msg_id) {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::DuplicateMsgId,
                    reason: format!("duplicate msg_id {msg_id}"),
                    fatal: false,
                });
                return;
            }
            self.enforce_inflight_limit(out);
            if frag.len() >= total_len {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::BadFrame,
                    reason: "v2 reached total_len without FIN".into(),
                    fatal: false,
                });
                return;
            }
            let mut buf = Vec::with_capacity(total_len.min(64 * 1024));
            buf.extend_from_slice(&frag);
            self.order.push_back(msg_id.clone());
            self.reassembly.insert(
                msg_id,
                ReassemblyEntry {
                    version: VERSION_V2,
                    msg_type,
                    total_len,
                    next_seq: 1,
                    buf,
                    created_at: Instant::now(),
                },
            );
            return;
        }

        let Some(mut entry) = self.reassembly.remove(&msg_id) else {
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::SeqMismatch,
                reason: format!("unexpected seq {seq} for unknown msg_id {msg_id}"),
                fatal: false,
            });
            return;
        };

        if entry.version != VERSION_V2
            || entry.msg_type != msg_type
            || entry.total_len != total_len
            || entry.next_seq != seq
        {
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::SeqMismatch,
                reason: format!("v2 fragment mismatch for msg_id {msg_id}"),
                fatal: false,
            });
            return;
        }

        if entry.buf.len() + frag.len() > entry.total_len {
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::MessageTooLarge,
                reason: format!("v2 assembled len exceeds total_len for {msg_id}"),
                fatal: false,
            });
            return;
        }

        entry.buf.extend_from_slice(&frag);
        entry.next_seq += 1;

        if is_fin {
            if entry.buf.len() != entry.total_len {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::BadFrame,
                    reason: format!("v2 FIN len mismatch for {msg_id}"),
                    fatal: false,
                });
                return;
            }
            out.push(ParseEvent::Message(DecodedMessage {
                version: VERSION_V2,
                msg_type: entry.msg_type,
                flags,
                msg_id,
                payload: entry.buf,
            }));
        } else if entry.buf.len() == entry.total_len {
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: format!("v2 reached total_len without FIN for {msg_id}"),
                fatal: false,
            });
        } else {
            self.reassembly.insert(msg_id, entry);
        }
    }

    fn step_v1(&mut self, out: &mut Vec<ParseEvent>) -> bool {
        if self.buf.len() < HEADER_SIZE_V1 {
            return false;
        }
        if !is_ascii_digits(&self.buf[4..8], 4) {
            self.buf.clear();
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "invalid v1 msg id".into(),
                fatal: true,
            });
            return false;
        }
        let msg_id = String::from_utf8_lossy(&self.buf[4..8]).into_owned();
        let total_len = u32::from_le_bytes(self.buf[8..12].try_into().unwrap()) as usize;
        let seq = u32::from_le_bytes(self.buf[12..16].try_into().unwrap());
        let frag_len = u32::from_le_bytes(self.buf[16..20].try_into().unwrap()) as usize;

        if total_len > self.max_message_size {
            self.buf.clear();
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::MessageTooLarge,
                reason: "v1 message too large".into(),
                fatal: true,
            });
            return false;
        }
        if frag_len > self.max_fragment_size || frag_len > total_len {
            self.buf.clear();
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::BadFrame,
                reason: "invalid v1 fragment length".into(),
                fatal: true,
            });
            return false;
        }

        let frame_len = HEADER_SIZE_V1 + frag_len;
        if self.buf.len() < frame_len {
            return false;
        }

        let frag = self.buf[HEADER_SIZE_V1..frame_len].to_vec();
        self.buf.drain(..frame_len);
        self.detected_version = Some(VERSION_V1);

        let assembled = if seq == 0 && frag.len() == total_len {
            self.reassembly.remove(&msg_id);
            Some(frag)
        } else if seq == 0 {
            self.enforce_inflight_limit(out);
            let mut buf = Vec::with_capacity(total_len.min(64 * 1024));
            buf.extend_from_slice(&frag);
            self.order.push_back(msg_id.clone());
            self.reassembly.insert(
                msg_id.clone(),
                ReassemblyEntry {
                    version: VERSION_V1,
                    msg_type: MsgType::Request,
                    total_len,
                    next_seq: 1,
                    buf,
                    created_at: Instant::now(),
                },
            );
            None
        } else if let Some(mut entry) = self.reassembly.remove(&msg_id) {
            if entry.version != VERSION_V1
                || entry.total_len != total_len
                || entry.next_seq != seq
                || entry.buf.len() + frag.len() > entry.total_len
            {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::SeqMismatch,
                    reason: format!("v1 seq mismatch for {msg_id}"),
                    fatal: false,
                });
                None
            } else {
                entry.buf.extend_from_slice(&frag);
                entry.next_seq += 1;
                if entry.buf.len() == entry.total_len {
                    Some(entry.buf)
                } else {
                    self.reassembly.insert(msg_id.clone(), entry);
                    None
                }
            }
        } else {
            out.push(ParseEvent::ProtocolError {
                code: ProtocolErrorCode::SeqMismatch,
                reason: format!("v1 orphan seq {seq} for {msg_id}"),
                fatal: false,
            });
            None
        };

        if let Some(raw_logical) = assembled {
            match unwrap_v1_logical(&msg_id, &raw_logical) {
                Ok(payload) => {
                    let msg_type = if msg_id == "0000" || msg_id == "0001" {
                        MsgType::Control
                    } else {
                        MsgType::Request
                    };
                    out.push(ParseEvent::Message(DecodedMessage {
                        version: VERSION_V1,
                        msg_type,
                        flags: FLAG_FIN,
                        msg_id,
                        payload,
                    }));
                }
                Err(reason) => {
                    out.push(ParseEvent::ProtocolError {
                        code: ProtocolErrorCode::BadFrame,
                        reason: reason.into(),
                        fatal: false,
                    });
                }
            }
        }
        true
    }

    fn enforce_inflight_limit(&mut self, out: &mut Vec<ParseEvent>) {
        while self.reassembly.len() >= self.max_inflight {
            let Some(oldest) = self.order.pop_front() else {
                break;
            };
            if self.reassembly.remove(&oldest).is_some() {
                out.push(ParseEvent::ProtocolError {
                    code: ProtocolErrorCode::InflightLimit,
                    reason: format!("evicted oldest inflight msg {oldest}"),
                    fatal: false,
                });
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc32c_matches_castagnoli_vector() {
        assert_eq!(crc32c(b"123456789"), 0xE306_9283);
        assert_eq!(crc32c(b""), 0x0000_0000);
    }

    #[test]
    fn v2_single_and_multi_fragment_roundtrip_and_resync() {
        let big: Vec<u8> = (0..25_000usize).map(|i| (i % 251) as u8).collect();
        let wire = encode_v2_message(MsgType::Request, FLAG_ACK_REQUIRED, "00000010", &big, 4096).unwrap();

        let mut parser = StreamParser::new(true);
        let mut events = Vec::new();
        // 前面故意塞 7 字节脏数据验证自动重同步
        let mut noisy = b"GARBAGE".to_vec();
        noisy.extend_from_slice(&wire);
        // 按奇数步长拆包喂入，验证粘包/半包处理
        for chunk in noisy.chunks(313) {
            parser.feed(chunk, &mut events);
        }
        assert_eq!(parser.detected_version(), Some(VERSION_V2));
        let msgs: Vec<_> = events
            .into_iter()
            .filter_map(|e| match e {
                ParseEvent::Message(m) => Some(m),
                _ => None,
            })
            .collect();
        assert_eq!(msgs.len(), 1);
        assert_eq!(msgs[0].msg_id, "00000010");
        assert_eq!(msgs[0].msg_type, MsgType::Request);
        assert_eq!(msgs[0].flags & FLAG_ACK_REQUIRED, FLAG_ACK_REQUIRED);
        assert_eq!(msgs[0].payload, big);
    }

    #[test]
    fn v1_legacy_emsg_multi_fragment_roundtrip() {
        let payload = b"hello legacy exmlrpc \xe4\xb8\xad\xe6\x96\x87".repeat(400);
        let wire = encode_v1_message("0012", &payload, 1024).unwrap();
        let mut parser = StreamParser::new(true);
        let mut events = Vec::new();
        for chunk in wire.chunks(137) {
            parser.feed(chunk, &mut events);
        }
        assert_eq!(parser.detected_version(), Some(VERSION_V1));
        assert_eq!(events.len(), 1);
        match &events[0] {
            ParseEvent::Message(m) => {
                assert_eq!(m.version, VERSION_V1);
                assert_eq!(m.msg_id, "0012");
                assert_eq!(m.payload, payload);
            }
            other => panic!("unexpected event: {other:?}"),
        }
    }

    #[test]
    fn v2_corrupted_crc_is_rejected() {
        let mut wire = encode_v2_message(MsgType::Request, 0, "00000011", b"hello", 8192).unwrap();
        let last = wire.len() - 1;
        wire[last] ^= 0xFF;
        let mut parser = StreamParser::new(true);
        let mut events = Vec::new();
        parser.feed(&wire, &mut events);
        assert!(events.iter().any(|e| matches!(
            e,
            ParseEvent::ProtocolError {
                code: ProtocolErrorCode::CrcMismatch,
                ..
            }
        )));
    }
}
