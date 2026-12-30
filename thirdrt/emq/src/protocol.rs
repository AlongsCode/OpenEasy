//! 纯 Rust NATS Core + JetStream 线协议解析器、编码器、URL 配置与主题匹配引擎。
//!
//! 完整支持 NATS 客户端协议：
//! - 服务端帧：`INFO`、`MSG`、`HMSG`、`PING`、`PONG`、`+OK`、`-ERR`
//! - 客户端帧：`CONNECT`、`PUB`、`HPUB`、`SUB`、`UNSUB`、`PING`、`PONG`
//! - NATS/1.0 消息头状态行解析（404 / 408 / 503 / 100 等 JetStream 状态码与键值头）
//! - URL 解析：`nats://`、`tls://`、`nats+tls://`、token / user:pass 认证、多节点、自定义 CA/mTLS PEM 参数
//! - NATS 主题通配符匹配（`*` 单段通配，`>` 尾部多段通配）

use std::collections::BTreeMap;
use std::fmt;
use std::time::Duration;

use bytes::{BufMut, BytesMut};
use tokio::io::{AsyncBufRead, AsyncBufReadExt, AsyncReadExt};

/// 单行协议控制头最大字节数（防止异常服务端耗尽内存）。
const MAX_CONTROL_LINE: usize = 64 * 1024;
/// 单条消息最大载荷上限默认保护（64 MiB，正常以 `INFO.max_payload` 为准）。
const MAX_FRAME_PAYLOAD: usize = 64 * 1024 * 1024;

// ============================================================================
// 1. Unified Error Type
// ============================================================================

#[derive(Clone, Debug)]
pub struct EmqError {
    pub code: i32,
    pub message: String,
    pub is_io: bool,
}

impl EmqError {
    pub fn io(msg: impl Into<String>) -> Self {
        Self {
            code: -101,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn timeout(msg: impl Into<String>) -> Self {
        Self {
            code: -102,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn protocol(msg: impl Into<String>) -> Self {
        Self {
            code: -103,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn server(msg: impl Into<String>) -> Self {
        Self {
            code: -104,
            message: msg.into(),
            is_io: false,
        }
    }

    pub fn invalid(msg: impl Into<String>) -> Self {
        Self {
            code: -105,
            message: msg.into(),
            is_io: false,
        }
    }

    pub fn not_connected() -> Self {
        Self {
            code: -106,
            message: "消息队列客户端尚未连接或连接已关闭".to_string(),
            is_io: true,
        }
    }

    pub fn no_responders(subject: &str) -> Self {
        Self {
            code: -107,
            message: format!("主题「{subject}」没有可用的响应者 (503 No Responders)"),
            is_io: false,
        }
    }

    pub fn jetstream(code: i32, msg: impl Into<String>) -> Self {
        Self {
            code: if code == 0 { -108 } else { code },
            message: msg.into(),
            is_io: false,
        }
    }
}

impl fmt::Display for EmqError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.message)
    }
}

impl std::error::Error for EmqError {}

// ============================================================================
// 2. NATS URL & Connection Configuration
// ============================================================================

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ServerEndpoint {
    pub host: String,
    pub port: u16,
    pub tls: bool,
    pub token: Option<String>,
    pub user: Option<String>,
    pub pass: Option<String>,
}

#[derive(Clone, Debug)]
pub struct NatsConfig {
    pub servers: Vec<ServerEndpoint>,
    pub timeout_ms: u64,
    pub client_name: String,
    pub tls_insecure: bool,
    pub tls_first: bool,
    pub ca_pem_path: Option<String>,
    pub client_cert_path: Option<String>,
    pub client_key_path: Option<String>,
    pub auto_reconnect: bool,
    pub max_reconnects: Option<usize>,
}

impl NatsConfig {
    pub fn timeout(&self) -> Duration {
        Duration::from_millis(self.timeout_ms.clamp(100, 300_000))
    }

    pub fn primary(&self) -> &ServerEndpoint {
        &self.servers[0]
    }
}

fn percent_decode(raw: &str) -> String {
    let bytes = raw.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0usize;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let (Some(hi), Some(lo)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                out.push((hi << 4) | lo);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[inline]
fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

fn parse_single_endpoint(
    raw: &str,
) -> Result<(ServerEndpoint, Vec<(String, String)>), EmqError> {
    let s = raw.trim();
    if s.is_empty() {
        return Err(EmqError::invalid("NATS 连接地址不能为空"));
    }

    let (tls, after_scheme) = if let Some(rest) = s.strip_prefix("nats+tls://") {
        (true, rest)
    } else if let Some(rest) = s.strip_prefix("tls://") {
        (true, rest)
    } else if let Some(rest) = s.strip_prefix("nats://") {
        (false, rest)
    } else if s.contains("://") {
        let scheme = s.split("://").next().unwrap_or("");
        return Err(EmqError::invalid(format!(
            "不支持的 NATS 协议头「{scheme}://」，仅支持 nats://、tls:// 或 nats+tls://"
        )));
    } else {
        (false, s)
    };

    let (authority_and_path, query_str) = match after_scheme.split_once('?') {
        Some((a, q)) => (a, Some(q)),
        None => (after_scheme, None),
    };

    // Strip any trailing path slash
    let authority = authority_and_path.split('/').next().unwrap_or("");
    if authority.is_empty() {
        return Err(EmqError::invalid(format!("无效的 NATS 地址: {raw}")));
    }

    let (userinfo, hostport) = match authority.rsplit_once('@') {
        Some((u, hp)) => (Some(u), hp),
        None => (None, authority),
    };

    let mut token: Option<String> = None;
    let mut user: Option<String> = None;
    let mut pass: Option<String> = None;
    if let Some(ui) = userinfo {
        if let Some((u, p)) = ui.split_once(':') {
            let u_dec = percent_decode(u);
            let p_dec = percent_decode(p);
            if u_dec.is_empty() {
                if !p_dec.is_empty() {
                    token = Some(p_dec);
                }
            } else {
                user = Some(u_dec);
                pass = Some(p_dec);
            }
        } else if !ui.is_empty() {
            token = Some(percent_decode(ui));
        }
    }

    let (host, port) = if let Some(rest) = hostport.strip_prefix('[') {
        let end = rest
            .find(']')
            .ok_or_else(|| EmqError::invalid(format!("IPv6 地址缺少闭合括号: {raw}")))?;
        let h = rest[..end].to_string();
        let after = &rest[end + 1..];
        let p = if after.is_empty() {
            4222
        } else if let Some(ps) = after.strip_prefix(':') {
            ps.parse::<u16>()
                .map_err(|_| EmqError::invalid(format!("无效的端口号: {ps}")))?
        } else {
            return Err(EmqError::invalid(format!("无效的主机端口格式: {raw}")));
        };
        (h, p)
    } else if let Some((h, ps)) = hostport.rsplit_once(':') {
        let p = ps
            .parse::<u16>()
            .map_err(|_| EmqError::invalid(format!("无效的端口号: {ps}")))?;
        (h.to_string(), p)
    } else {
        (hostport.to_string(), 4222)
    };

    if host.is_empty() {
        return Err(EmqError::invalid(format!("NATS 主机名不能为空: {raw}")));
    }

    let mut qparams = Vec::new();
    if let Some(q) = query_str {
        for pair in q.split('&') {
            if pair.is_empty() {
                continue;
            }
            let (k, v) = pair.split_once('=').unwrap_or((pair, ""));
            qparams.push((percent_decode(k), percent_decode(v)));
        }
    }

    Ok((
        ServerEndpoint {
            host,
            port,
            tls,
            token,
            user,
            pass,
        },
        qparams,
    ))
}

pub fn parse_nats_url(raw: &str, timeout_override_ms: Option<u64>) -> Result<NatsConfig, EmqError> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err(EmqError::invalid("NATS 连接地址不能为空"));
    }

    let mut servers = Vec::new();
    let mut timeout_ms = 5_000u64;
    let mut client_name = "emq-rust".to_string();
    let mut tls_insecure = false;
    let mut tls_first = false;
    let mut ca_pem_path: Option<String> = None;
    let mut client_cert_path: Option<String> = None;
    let mut client_key_path: Option<String> = None;
    let mut auto_reconnect = true;
    let mut max_reconnects: Option<usize> = None;
    let mut q_token: Option<String> = None;
    let mut q_user: Option<String> = None;
    let mut q_pass: Option<String> = None;

    for part in trimmed.split(',') {
        let p = part.trim();
        if p.is_empty() {
            continue;
        }
        let (ep, qparams) = parse_single_endpoint(p)?;
        for (k, v) in qparams {
            match k.to_ascii_lowercase().as_str() {
                "timeout" | "timeout_ms" => {
                    if let Ok(ms) = v.parse::<u64>() {
                        if ms > 0 {
                            timeout_ms = ms;
                        }
                    }
                }
                "name" | "client_name" => {
                    if !v.is_empty() {
                        client_name = v;
                    }
                }
                "insecure" | "tls_insecure" => {
                    tls_insecure = v == "1" || v.eq_ignore_ascii_case("true") || v == "真";
                }
                "tls_first" => {
                    tls_first = v == "1" || v.eq_ignore_ascii_case("true") || v == "真";
                }
                "ca" | "ca_cert" => {
                    if !v.is_empty() {
                        ca_pem_path = Some(v);
                    }
                }
                "cert" | "client_cert" => {
                    if !v.is_empty() {
                        client_cert_path = Some(v);
                    }
                }
                "key" | "client_key" => {
                    if !v.is_empty() {
                        client_key_path = Some(v);
                    }
                }
                "reconnect" | "auto_reconnect" => {
                    auto_reconnect = !(v == "0" || v.eq_ignore_ascii_case("false") || v == "假");
                }
                "max_reconnects" => {
                    if let Ok(n) = v.parse::<usize>() {
                        max_reconnects = Some(n);
                    }
                }
                "token" | "auth_token" => {
                    if !v.is_empty() {
                        q_token = Some(v);
                    }
                }
                "user" | "username" => {
                    if !v.is_empty() {
                        q_user = Some(v);
                    }
                }
                "pass" | "password" => {
                    if !v.is_empty() {
                        q_pass = Some(v);
                    }
                }
                _ => {}
            }
        }
        servers.push(ep);
    }

    if servers.is_empty() {
        return Err(EmqError::invalid("未提供有效的 NATS 服务器地址"));
    }

    // Apply query-level auth defaults to endpoints that don't specify inline credentials
    for ep in &mut servers {
        if ep.token.is_none() && ep.user.is_none() {
            if let Some(ref t) = q_token {
                ep.token = Some(t.clone());
            } else if let Some(ref u) = q_user {
                ep.user = Some(u.clone());
                ep.pass = q_pass.clone();
            }
        }
    }

    if let Some(ms) = timeout_override_ms {
        if ms > 0 {
            timeout_ms = ms;
        }
    }

    Ok(NatsConfig {
        servers,
        timeout_ms,
        client_name,
        tls_insecure,
        tls_first,
        ca_pem_path,
        client_cert_path,
        client_key_path,
        auto_reconnect,
        max_reconnects,
    })
}

// ============================================================================
// 3. Protocol Types (INFO / Headers / Frames)
// ============================================================================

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

// ============================================================================
// 4. Token Validation & Subject Wildcard Matching
// ============================================================================

pub fn validate_subject(subject: &str) -> Result<(), EmqError> {
    if subject.is_empty() {
        return Err(EmqError::invalid("NATS 主题不能为空"));
    }
    if subject
        .bytes()
        .any(|b| b == b' ' || b == b'\t' || b == b'\r' || b == b'\n' || b == 0)
    {
        return Err(EmqError::invalid(format!(
            "NATS 主题不能包含空白或控制字符: {subject}"
        )));
    }
    Ok(())
}

pub fn validate_token(label: &str, value: &str) -> Result<(), EmqError> {
    if value.is_empty() {
        return Err(EmqError::invalid(format!("{label} 不能为空")));
    }
    if value
        .bytes()
        .any(|b| b == b' ' || b == b'\t' || b == b'\r' || b == b'\n' || b == 0)
    {
        return Err(EmqError::invalid(format!(
            "{label} 不能包含空白或控制字符: {value}"
        )));
    }
    Ok(())
}

/// NATS 主题通配符匹配：`.` 分段，`*` 匹配恰好一段，`>` 匹配尾部一段或多段。
pub fn nats_subject_match(pattern: &str, subject: &str) -> bool {
    if pattern.is_empty() || subject.is_empty() {
        return false;
    }
    if pattern == subject {
        return true;
    }
    let p_toks: Vec<&str> = pattern.split('.').collect();
    let s_toks: Vec<&str> = subject.split('.').collect();
    let mut i = 0usize;
    while i < p_toks.len() {
        let pt = p_toks[i];
        if pt == ">" {
            return i == p_toks.len() - 1 && i < s_toks.len();
        }
        if i >= s_toks.len() {
            return false;
        }
        if pt != "*" && pt != s_toks[i] {
            return false;
        }
        i += 1;
    }
    i == s_toks.len()
}

// ============================================================================
// 5. Client -> Server Wire Encoders
// ============================================================================

pub fn encode_connect(cfg: &NatsConfig, ep: &ServerEndpoint, tls_active: bool, out: &mut BytesMut) {
    let mut obj = serde_json::Map::new();
    obj.insert("verbose".into(), serde_json::Value::Bool(false));
    obj.insert("pedantic".into(), serde_json::Value::Bool(false));
    obj.insert("tls_required".into(), serde_json::Value::Bool(tls_active));
    obj.insert("name".into(), serde_json::Value::String(cfg.client_name.clone()));
    obj.insert("lang".into(), serde_json::Value::String("rust".into()));
    obj.insert("version".into(), serde_json::Value::String("1.0.0".into()));
    obj.insert("protocol".into(), serde_json::Value::Number(1.into()));
    obj.insert("headers".into(), serde_json::Value::Bool(true));
    obj.insert("no_responders".into(), serde_json::Value::Bool(true));
    obj.insert("echo".into(), serde_json::Value::Bool(true));

    if let Some(ref tok) = ep.token {
        obj.insert("auth_token".into(), serde_json::Value::String(tok.clone()));
    }
    if let Some(ref u) = ep.user {
        obj.insert("user".into(), serde_json::Value::String(u.clone()));
    }
    if let Some(ref p) = ep.pass {
        obj.insert("pass".into(), serde_json::Value::String(p.clone()));
    }

    let json = serde_json::Value::Object(obj).to_string();
    out.put_slice(b"CONNECT ");
    out.put_slice(json.as_bytes());
    out.put_slice(b"\r\n");
}

pub fn encode_ping(out: &mut BytesMut) {
    out.put_slice(b"PING\r\n");
}

pub fn encode_pong(out: &mut BytesMut) {
    out.put_slice(b"PONG\r\n");
}

pub fn encode_pub(
    subject: &str,
    reply_to: Option<&str>,
    payload: &[u8],
    out: &mut BytesMut,
) -> Result<(), EmqError> {
    validate_subject(subject)?;
    if let Some(r) = reply_to {
        validate_subject(r)?;
    }
    out.put_slice(b"PUB ");
    out.put_slice(subject.as_bytes());
    if let Some(r) = reply_to {
        out.put_u8(b' ');
        out.put_slice(r.as_bytes());
    }
    out.put_u8(b' ');
    out.put_slice(payload.len().to_string().as_bytes());
    out.put_slice(b"\r\n");
    out.put_slice(payload);
    out.put_slice(b"\r\n");
    Ok(())
}

pub fn encode_hpub(
    subject: &str,
    reply_to: Option<&str>,
    headers: &NatsHeaders,
    payload: &[u8],
    out: &mut BytesMut,
) -> Result<(), EmqError> {
    validate_subject(subject)?;
    if let Some(r) = reply_to {
        validate_subject(r)?;
    }
    let hdr_wire = headers.encode_wire();
    let total_len = hdr_wire.len() + payload.len();
    out.put_slice(b"HPUB ");
    out.put_slice(subject.as_bytes());
    if let Some(r) = reply_to {
        out.put_u8(b' ');
        out.put_slice(r.as_bytes());
    }
    out.put_u8(b' ');
    out.put_slice(hdr_wire.len().to_string().as_bytes());
    out.put_u8(b' ');
    out.put_slice(total_len.to_string().as_bytes());
    out.put_slice(b"\r\n");
    out.put_slice(&hdr_wire);
    out.put_slice(payload);
    out.put_slice(b"\r\n");
    Ok(())
}

pub fn encode_sub(
    subject: &str,
    queue_group: Option<&str>,
    sid: u64,
    out: &mut BytesMut,
) -> Result<(), EmqError> {
    validate_subject(subject)?;
    if let Some(q) = queue_group {
        validate_token("队列组", q)?;
    }
    out.put_slice(b"SUB ");
    out.put_slice(subject.as_bytes());
    if let Some(q) = queue_group {
        out.put_u8(b' ');
        out.put_slice(q.as_bytes());
    }
    out.put_u8(b' ');
    out.put_slice(sid.to_string().as_bytes());
    out.put_slice(b"\r\n");
    Ok(())
}

pub fn encode_unsub(sid: u64, max_msgs: Option<u64>, out: &mut BytesMut) {
    out.put_slice(b"UNSUB ");
    out.put_slice(sid.to_string().as_bytes());
    if let Some(m) = max_msgs {
        if m > 0 {
            out.put_u8(b' ');
            out.put_slice(m.to_string().as_bytes());
        }
    }
    out.put_slice(b"\r\n");
}

// ============================================================================
// 6. Server -> Client Async Wire Frame Reader
// ============================================================================

async fn read_crlf_line<R: AsyncBufRead + Unpin>(reader: &mut R) -> Result<String, EmqError> {
    let mut raw = Vec::with_capacity(128);
    loop {
        let n = reader
            .read_until(b'\n', &mut raw)
            .await
            .map_err(|e| EmqError::io(format!("读取 NATS 协议行失败: {e}")))?;
        if n == 0 {
            return Err(EmqError::io("NATS 连接已被远端关闭 (EOF)"));
        }
        if raw.len() > MAX_CONTROL_LINE {
            return Err(EmqError::protocol("NATS 控制行超出安全长度上限"));
        }
        if raw.ends_with(b"\n") {
            break;
        }
    }
    if raw.ends_with(b"\r\n") {
        raw.truncate(raw.len() - 2);
    } else if raw.ends_with(b"\n") {
        raw.truncate(raw.len() - 1);
    }
    Ok(String::from_utf8_lossy(&raw).into_owned())
}

async fn read_exact_with_crlf<R: AsyncBufRead + Unpin>(
    reader: &mut R,
    len: usize,
) -> Result<Vec<u8>, EmqError> {
    if len > MAX_FRAME_PAYLOAD {
        return Err(EmqError::protocol(format!(
            "NATS 帧载荷长度超出上限: {len} 字节"
        )));
    }
    let mut buf = vec![0u8; len];
    if len > 0 {
        reader
            .read_exact(&mut buf)
            .await
            .map_err(|e| EmqError::io(format!("读取 NATS 消息体失败: {e}")))?;
    }
    let mut crlf = [0u8; 2];
    reader
        .read_exact(&mut crlf)
        .await
        .map_err(|e| EmqError::io(format!("读取 NATS 消息尾部 CRLF 失败: {e}")))?;
    if &crlf != b"\r\n" {
        return Err(EmqError::protocol("NATS 载荷结尾缺少 \\r\\n 分隔符"));
    }
    Ok(buf)
}

pub async fn read_server_op<R: AsyncBufRead + Unpin>(reader: &mut R) -> Result<ServerOp, EmqError> {
    loop {
        let line = read_crlf_line(reader).await?;
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }

        // Fast uppercase prefix match (NATS ops are case-insensitive per spec)
        let (op, rest) = match trimmed.split_once(|c: char| c.is_ascii_whitespace()) {
            Some((o, r)) => (o, r.trim()),
            None => (trimmed, ""),
        };

        if op.eq_ignore_ascii_case("MSG") {
            let parts: Vec<&str> = rest.split_whitespace().collect();
            let (subject, sid_s, reply_to, len_s) = match parts.len() {
                3 => (parts[0], parts[1], None, parts[2]),
                4 => (parts[0], parts[1], Some(parts[2].to_string()), parts[3]),
                _ => {
                    return Err(EmqError::protocol(format!("无效的 MSG 控制行: {line}")));
                }
            };
            let sid = sid_s
                .parse::<u64>()
                .map_err(|_| EmqError::protocol(format!("无效的 MSG sid: {sid_s}")))?;
            let payload_len = len_s
                .parse::<usize>()
                .map_err(|_| EmqError::protocol(format!("无效的 MSG 长度: {len_s}")))?;
            let payload = read_exact_with_crlf(reader, payload_len).await?;
            return Ok(ServerOp::Msg(NatsMessage {
                subject: subject.to_string(),
                sid,
                reply_to,
                headers: NatsHeaders::new(),
                payload,
            }));
        }

        if op.eq_ignore_ascii_case("HMSG") {
            let parts: Vec<&str> = rest.split_whitespace().collect();
            let (subject, sid_s, reply_to, hlen_s, tlen_s) = match parts.len() {
                4 => (parts[0], parts[1], None, parts[2], parts[3]),
                5 => (
                    parts[0],
                    parts[1],
                    Some(parts[2].to_string()),
                    parts[3],
                    parts[4],
                ),
                _ => {
                    return Err(EmqError::protocol(format!("无效的 HMSG 控制行: {line}")));
                }
            };
            let sid = sid_s
                .parse::<u64>()
                .map_err(|_| EmqError::protocol(format!("无效的 HMSG sid: {sid_s}")))?;
            let hdr_len = hlen_s
                .parse::<usize>()
                .map_err(|_| EmqError::protocol(format!("无效的 HMSG 头长度: {hlen_s}")))?;
            let total_len = tlen_s
                .parse::<usize>()
                .map_err(|_| EmqError::protocol(format!("无效的 HMSG 总长度: {tlen_s}")))?;
            if hdr_len > total_len {
                return Err(EmqError::protocol(format!(
                    "HMSG 头长度({hdr_len})大于总长度({total_len})"
                )));
            }
            let raw = read_exact_with_crlf(reader, total_len).await?;
            let headers = NatsHeaders::parse_wire(&raw[..hdr_len])?;
            let payload = raw[hdr_len..].to_vec();
            return Ok(ServerOp::Msg(NatsMessage {
                subject: subject.to_string(),
                sid,
                reply_to,
                headers,
                payload,
            }));
        }

        if op.eq_ignore_ascii_case("PING") {
            return Ok(ServerOp::Ping);
        }
        if op.eq_ignore_ascii_case("PONG") {
            return Ok(ServerOp::Pong);
        }
        if op.eq_ignore_ascii_case("+OK") {
            return Ok(ServerOp::Ok);
        }
        if op.eq_ignore_ascii_case("-ERR") {
            let msg = rest.trim_matches('\'').trim_matches('"').to_string();
            return Ok(ServerOp::Err(msg));
        }
        if op.eq_ignore_ascii_case("INFO") {
            let info = ServerInfo::from_json_str(rest)?;
            return Ok(ServerOp::Info(info));
        }

        return Err(EmqError::protocol(format!("未知的 NATS 协议帧: {line}")));
    }
}
