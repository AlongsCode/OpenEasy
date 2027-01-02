//! ERPC 2.0（`ERPC` + 32B 头 + `CRC32C`）与 ERPC 1.0（`EMSG` + 20B 头）编解码。

mod codec;
mod parser;

pub use codec::{
    crc32c, decode_ctrl_ack, decode_ctrl_hello, decode_ctrl_settings, encode_ctrl_ack,
    encode_ctrl_close, encode_ctrl_goaway, encode_ctrl_hello, encode_ctrl_protocol_error,
    encode_ctrl_settings, encode_v1_cancel, encode_v1_close, encode_v1_message, encode_v2_control,
    encode_v2_frame, encode_v2_message, format_msg_id_v1, format_msg_id_v2, is_ascii_digits,
};
pub use parser::{DecodedMessage, ParseEvent, StreamParser};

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
