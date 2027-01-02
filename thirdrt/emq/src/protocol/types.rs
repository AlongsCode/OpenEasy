//! NATS 协议核心数据类型（INFO、消息头、消息体与服务端操作帧）。

use std::collections::BTreeMap;

use super::EmqError;

#[derive(Clone, Debug, Default)]
pub struct ServerInfo {
    pub server_id: String,
    pub server_name: String,
    pub version: String,
    pub proto: i32,
    pub max_payload: usize,
    pub headers: bool,
    pub tls_required: bool,
    pub tls_verify: bool,
    pub jetstream: bool,
    pub connect_urls: Vec<String>,
}

impl ServerInfo {
    pub fn from_json_str(json: &str) -> Result<Self, EmqError> {
        let v: serde_json::Value = serde_json::from_str(json)
            .map_err(|e| EmqError::protocol(format!("解析 NATS INFO JSON 失败: {e}")))?;
        let obj = v
            .as_object()
            .ok_or_else(|| EmqError::protocol("NATS INFO 载荷不是 JSON 对象"))?;
        Ok(Self {
            server_id: obj
                .get("server_id")
                .and_then(|x| x.as_str())
                .unwrap_or("")
                .to_string(),
            server_name: obj
                .get("server_name")
                .and_then(|x| x.as_str())
                .unwrap_or("")
                .to_string(),
            version: obj
                .get("version")
                .and_then(|x| x.as_str())
                .unwrap_or("")
                .to_string(),
            proto: obj.get("proto").and_then(|x| x.as_i64()).unwrap_or(1) as i32,
            max_payload: obj
                .get("max_payload")
                .and_then(|x| x.as_u64())
                .unwrap_or(1024 * 1024) as usize,
            headers: obj.get("headers").and_then(|x| x.as_bool()).unwrap_or(true),
            tls_required: obj
                .get("tls_required")
                .and_then(|x| x.as_bool())
                .unwrap_or(false),
            tls_verify: obj
                .get("tls_verify")
                .and_then(|x| x.as_bool())
                .unwrap_or(false),
            jetstream: obj
                .get("jetstream")
                .and_then(|x| x.as_bool())
                .unwrap_or(false),
            connect_urls: obj
                .get("connect_urls")
                .and_then(|x| x.as_array())
                .map(|arr| {
                    arr.iter()
                        .filter_map(|i| i.as_str().map(ToString::to_string))
                        .collect()
                })
                .unwrap_or_default(),
        })
    }
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct NatsHeaders {
    pub status: Option<u16>,
    pub description: Option<String>,
    pub entries: Vec<(String, String)>,
}

impl NatsHeaders {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn insert(&mut self, key: impl Into<String>, value: impl Into<String>) {
        self.entries.push((key.into(), value.into()));
    }

    pub fn get(&self, key: &str) -> Option<&str> {
        self.entries
            .iter()
            .find(|(k, _)| k.eq_ignore_ascii_case(key))
            .map(|(_, v)| v.as_str())
    }

    pub fn is_empty(&self) -> bool {
        self.status.is_none() && self.entries.is_empty()
    }

    pub fn to_json_value(&self) -> serde_json::Value {
        let mut map = serde_json::Map::new();
        for (k, v) in &self.entries {
            map.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        if let Some(st) = self.status {
            map.entry("Status".to_string())
                .or_insert_with(|| serde_json::Value::String(st.to_string()));
        }
        if let Some(ref desc) = self.description {
            if !desc.is_empty() {
                map.entry("Description".to_string())
                    .or_insert_with(|| serde_json::Value::String(desc.clone()));
            }
        }
        serde_json::Value::Object(map)
    }

    pub fn from_json_str(raw: &str) -> Result<Self, EmqError> {
        let t = raw.trim();
        if t.is_empty() {
            return Ok(Self::new());
        }
        let val: serde_json::Value = serde_json::from_str(t)
            .map_err(|e| EmqError::invalid(format!("消息头 JSON 解析失败: {e}")))?;
        let obj = val
            .as_object()
            .ok_or_else(|| EmqError::invalid("消息头 JSON 必须是对象格式 {\"Key\":\"Value\"}"))?;
        let mut h = Self::new();
        for (k, v) in obj {
            let val_str = match v {
                serde_json::Value::String(s) => s.clone(),
                serde_json::Value::Null => String::new(),
                other => other.to_string(),
            };
            h.insert(k.clone(), val_str);
        }
        Ok(h)
    }

    /// 编码为 NATS/1.0 线协议头部块（以 `\r\n\r\n` 结尾）。
    pub fn encode_wire(&self) -> Vec<u8> {
        let mut buf = Vec::with_capacity(64);
        buf.extend_from_slice(b"NATS/1.0");
        if let Some(st) = self.status {
            buf.push(b' ');
            buf.extend_from_slice(st.to_string().as_bytes());
            if let Some(ref desc) = self.description {
                if !desc.is_empty() {
                    buf.push(b' ');
                    buf.extend_from_slice(sanitize_header_part(desc).as_bytes());
                }
            }
        }
        buf.extend_from_slice(b"\r\n");
        for (k, v) in &self.entries {
            let ck = sanitize_header_part(k);
            if ck.is_empty() {
                continue;
            }
            let cv = sanitize_header_part(v);
            buf.extend_from_slice(ck.as_bytes());
            buf.extend_from_slice(b": ");
            buf.extend_from_slice(cv.as_bytes());
            buf.extend_from_slice(b"\r\n");
        }
        buf.extend_from_slice(b"\r\n");
        buf
    }

    /// 解析 `HMSG` 中前 `hdr_len` 字节的 NATS/1.0 头部块。
    pub fn parse_wire(raw: &[u8]) -> Result<Self, EmqError> {
        let text = String::from_utf8_lossy(raw);
        let mut lines = text.split("\r\n");
        let first = lines
            .next()
            .ok_or_else(|| EmqError::protocol("NATS HMSG 缺少 NATS/1.0 头部状态行"))?;
        let rest = first
            .strip_prefix("NATS/1.0")
            .ok_or_else(|| EmqError::protocol(format!("无效的 NATS 头部版本行: {first}")))?
            .trim();

        let mut hdrs = NatsHeaders::new();
        if !rest.is_empty() {
            let mut parts = rest.splitn(2, |c: char| c.is_ascii_whitespace());
            if let Some(code_str) = parts.next() {
                if let Ok(code) = code_str.parse::<u16>() {
                    hdrs.status = Some(code);
                    if let Some(desc) = parts.next() {
                        let d = desc.trim();
                        if !d.is_empty() {
                            hdrs.description = Some(d.to_string());
                        }
                    }
                }
            }
        }

        for line in lines {
            if line.is_empty() {
                break;
            }
            if let Some((k, v)) = line.split_once(':') {
                hdrs.entries
                    .push((k.trim().to_string(), v.trim().to_string()));
            }
        }

        Ok(hdrs)
    }

    pub fn to_btreemap(&self) -> BTreeMap<String, String> {
        let mut m = BTreeMap::new();
        for (k, v) in &self.entries {
            m.insert(k.clone(), v.clone());
        }
        m
    }
}

#[inline]
fn sanitize_header_part(s: &str) -> String {
    s.chars()
        .filter(|&c| c != '\r' && c != '\n' && c != '\0')
        .collect()
}

#[derive(Clone, Debug)]
pub struct NatsMessage {
    pub subject: String,
    pub sid: u64,
    pub reply_to: Option<String>,
    pub headers: NatsHeaders,
    pub payload: Vec<u8>,
}

impl NatsMessage {
    /// 从 JetStream `$JS.ACK.*` 回复主题或 `Nats-Sequence` 头中解析流序号。
    pub fn jetstream_sequence(&self) -> i64 {
        if let Some(ref reply) = self.reply_to {
            if let Some(seq) = parse_js_ack_sequence(reply) {
                return seq;
            }
        }
        if let Some(seq_str) = self.headers.get("Nats-Sequence") {
            if let Ok(seq) = seq_str.trim().parse::<i64>() {
                return seq;
            }
        }
        0
    }
}

/// 解析 NATS JetStream `$JS.ACK.*` 回复主题中的流序号（兼容 9 段标准格式与 11+ 段含域/账户格式）。
pub fn parse_js_ack_sequence(reply_to: &str) -> Option<i64> {
    let tokens: Vec<&str> = reply_to.split('.').collect();
    if tokens.len() < 9 || tokens[0] != "$JS" || tokens[1] != "ACK" {
        return None;
    }
    if tokens.len() == 9 {
        // $JS.ACK.<stream>.<consumer>.<delivered>.<stream_seq>.<consumer_seq>.<ts>.<pending>
        tokens[5].parse::<i64>().ok()
    } else if tokens.len() >= 11 {
        // $JS.ACK.<domain>.<acc_hash>.<stream>.<consumer>.<delivered>.<stream_seq>.<consumer_seq>.<ts>.<pending>[...]
        tokens[7].parse::<i64>().ok()
    } else {
        None
    }
}

#[derive(Clone, Debug)]
pub enum ServerOp {
    Info(ServerInfo),
    Msg(NatsMessage),
    Ping,
    Pong,
    Ok,
    Err(String),
}
