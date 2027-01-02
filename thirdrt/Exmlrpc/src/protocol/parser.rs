//! 流式解析与分片重组器（自动同时识别 ERPC 1.0 EMSG 与 ERPC 2.0 ERPC）。

use std::collections::{HashMap, VecDeque};
use std::time::{Duration, Instant};

use super::codec::unwrap_v1_logical;
use super::{
    crc32c, is_ascii_digits, ConnSettings, MsgType, ProtocolErrorCode, CRC_SIZE_V2,
    FLAGS_KNOWN_MASK, FLAG_FIN, HEADER_SIZE_V1, HEADER_SIZE_V2, MAGIC_V1, MAGIC_V2,
    MAX_FRAGMENT_SIZE, MAX_INFLIGHT_MESSAGES, MAX_MESSAGE_SIZE, REASSEMBLY_TIMEOUT_MS,
    RESYNC_WINDOW, VERSION_V1, VERSION_V2,
};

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
