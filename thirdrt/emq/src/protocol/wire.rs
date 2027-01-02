//! NATS 主题校验与通配符匹配、客户端帧编码与服务端异步帧解析。

use bytes::{BufMut, BytesMut};
use tokio::io::{AsyncBufRead, AsyncBufReadExt, AsyncReadExt};

use super::{
    EmqError, NatsConfig, NatsHeaders, NatsMessage, ServerEndpoint, ServerInfo, ServerOp,
};

/// 单行协议控制头最大字节数（防止异常服务端耗尽内存）。
const MAX_CONTROL_LINE: usize = 64 * 1024;
/// 单条消息最大载荷上限默认保护（64 MiB，正常以 `INFO.max_payload` 为准）。
const MAX_FRAME_PAYLOAD: usize = 64 * 1024 * 1024;

// ============================================================================
// Token Validation & Subject Wildcard Matching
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
// Client -> Server Wire Encoders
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
// Server -> Client Async Wire Frame Reader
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
