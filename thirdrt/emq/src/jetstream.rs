//! NATS JetStream 持久化流、持久化消费者、去重持久发布与 `队列消息` 显式确认引擎。
//!
//! 严格遵循 NATS JetStream 线协议约定：
//! - 创建流：`$JS.API.STREAM.CREATE.<stream>`
//! - 删除流：`$JS.API.STREAM.DELETE.<stream>`
//! - 持久发布：`PUB` / `HPUB`（附 `Nats-Msg-Id` 去重头）等待 `PubAck` JSON `{stream, seq, duplicate}`
//! - 创建消费者：`$JS.API.CONSUMER.CREATE.<stream>.<durable>`（`ack_policy: "explicit"`, `deliver_policy: "all"`）
//! - 拉取消息：`$JS.API.CONSUMER.MSG.NEXT.<stream>.<durable>`（`{"batch":1,"expires":ns,"no_wait":false}`）
//! - 显式确认：`+ACK`、`-NAK` / `-NAK {"delay":ns}`、`+TERM`、`+WPI`

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Duration;

use crate::client::NatsSession;
use crate::protocol::{
    validate_subject, validate_token, EmqError, NatsHeaders, NatsMessage,
};
use crate::types::block_on;

// ============================================================================
// 1. QueueMessageInner (Backing Arc for EDK Type 1 `队列消息`)
// ============================================================================

pub struct QueueMessageInner {
    pub valid: bool,
    pub subject: String,
    pub reply_to: Option<String>,
    pub headers: NatsHeaders,
    pub payload: Vec<u8>,
    pub sequence: i64,
    session: Option<Arc<NatsSession>>,
    settled: AtomicBool,
}

impl QueueMessageInner {
    pub fn empty() -> Self {
        Self {
            valid: false,
            subject: String::new(),
            reply_to: None,
            headers: NatsHeaders::new(),
            payload: Vec::new(),
            sequence: 0,
            session: None,
            settled: AtomicBool::new(false),
        }
    }

    pub fn from_nats(msg: NatsMessage, session: Option<Arc<NatsSession>>) -> Self {
        let sequence = msg.jetstream_sequence();
        Self {
            valid: true,
            subject: msg.subject,
            reply_to: msg.reply_to,
            headers: msg.headers,
            payload: msg.payload,
            sequence,
            session,
            settled: AtomicBool::new(false),
        }
    }

    pub fn is_valid(&self) -> bool {
        self.valid
    }

    pub fn is_settled(&self) -> bool {
        self.settled.load(Ordering::Acquire)
    }

    pub fn is_jetstream_ackable(&self) -> bool {
        self.valid
            && self
                .reply_to
                .as_deref()
                .map(|r| r.starts_with("$JS.ACK."))
                .unwrap_or(false)
    }

    pub fn subject(&self) -> &str {
        &self.subject
    }

    pub fn reply_to(&self) -> &str {
        self.reply_to.as_deref().unwrap_or("")
    }

    pub fn text(&self) -> String {
        String::from_utf8_lossy(&self.payload).into_owned()
    }

    pub fn bytes(&self) -> &[u8] {
        &self.payload
    }

    pub fn headers_json(&self) -> String {
        self.headers.to_json_value().to_string()
    }

    pub fn sequence(&self) -> i64 {
        self.sequence
    }

    async fn publish_ack_payload(&self, ack_bytes: &[u8], mark_settled: bool) -> Result<(), EmqError> {
        if !self.valid {
            return Err(EmqError::invalid("无效的队列消息对象"));
        }
        let reply = self
            .reply_to
            .as_deref()
            .filter(|r| !r.is_empty())
            .ok_or_else(|| EmqError::invalid("该消息不包含回复/确认主题 (reply_to)"))?;
        let sess = self.session.as_ref().ok_or_else(EmqError::not_connected)?;
        sess.publish(reply, None, None, ack_bytes).await?;
        if mark_settled {
            self.settled.store(true, Ordering::Release);
        }
        Ok(())
    }

    /// 发送 `+ACK` 显式确认。
    pub async fn ack_async(&self) -> Result<(), EmqError> {
        self.publish_ack_payload(b"+ACK", true).await
    }

    pub fn ack_sync(&self) -> bool {
        block_on(self.ack_async()).is_ok()
    }

    /// 发送 `-NAK` 或延迟重投 `-NAK {"delay":<ns>}`。
    pub async fn nak_async(&self, delay_ms: Option<i64>) -> Result<(), EmqError> {
        match delay_ms {
            Some(ms) if ms > 0 => {
                let ns = (ms as i128).saturating_mul(1_000_000);
                let wire = format!("-NAK {{\"delay\":{ns}}}");
                self.publish_ack_payload(wire.as_bytes(), true).await
            }
            _ => self.publish_ack_payload(b"-NAK", true).await,
        }
    }

    pub fn nak_sync(&self, delay_ms: Option<i64>) -> bool {
        block_on(self.nak_async(delay_ms)).is_ok()
    }

    /// 发送 `+TERM` 终止投递（不再重试 / 进入死信语义）。
    pub async fn term_async(&self) -> Result<(), EmqError> {
        self.publish_ack_payload(b"+TERM", true).await
    }

    pub fn term_sync(&self) -> bool {
        block_on(self.term_async()).is_ok()
    }

    /// 发送 `+WPI` 续期心跳（重置服务端 AckWait 计时器，不结束本条消息确认状态）。
    pub async fn in_progress_async(&self) -> Result<(), EmqError> {
        self.publish_ack_payload(b"+WPI", false).await
    }

    pub fn in_progress_sync(&self) -> bool {
        block_on(self.in_progress_async()).is_ok()
    }

    /// Core NATS 请求-回复场景：直接向 `reply_to` 回传载荷。
    pub async fn reply_async(&self, payload: &[u8]) -> Result<(), EmqError> {
        self.publish_ack_payload(payload, false).await
    }

    pub fn reply_sync(&self, payload: &str) -> bool {
        block_on(self.reply_async(payload.as_bytes())).is_ok()
    }
}

// ============================================================================
// 2. JetStream API Operations
// ============================================================================

fn validate_js_name(label: &str, name: &str) -> Result<(), EmqError> {
    validate_token(label, name)?;
    if name.contains('.') || name.contains('*') || name.contains('>') {
        return Err(EmqError::invalid(format!(
            "{label} 不能包含 '.'、'*' 或 '>': {name}"
        )));
    }
    Ok(())
}

fn check_js_api_error(val: &serde_json::Value) -> Result<(), EmqError> {
    if let Some(err) = val.get("error").and_then(|v| v.as_object()) {
        let code = err
            .get("err_code")
            .or_else(|| err.get("code"))
            .and_then(|v| v.as_i64())
            .unwrap_or(-108) as i32;
        let desc = err
            .get("description")
            .and_then(|v| v.as_str())
            .unwrap_or("JetStream API 错误");
        return Err(EmqError::jetstream(code, format!("JetStream 错误 ({code}): {desc}")));
    }
    Ok(())
}

fn parse_subjects_list(raw: &str) -> Result<Vec<String>, EmqError> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err(EmqError::invalid("主题列表JSON 不能为空"));
    }
    if trimmed.starts_with('[') {
        let val: serde_json::Value = serde_json::from_str(trimmed)
            .map_err(|e| EmqError::invalid(format!("主题列表JSON 解析失败: {e}")))?;
        let arr = val
            .as_array()
            .ok_or_else(|| EmqError::invalid("主题列表JSON 必须是字符串数组"))?;
        let mut out = Vec::with_capacity(arr.len());
        for item in arr {
            let s = item
                .as_str()
                .ok_or_else(|| EmqError::invalid("主题列表JSON 数组元素必须为文本"))?
                .trim();
            validate_subject(s)?;
            out.push(s.to_string());
        }
        if out.is_empty() {
            return Err(EmqError::invalid("主题列表至少需要包含一个有效主题"));
        }
        Ok(out)
    } else {
        // 兼容单个主题或逗号分隔主题列表简写
        let mut out = Vec::new();
        for part in trimmed.split(',') {
            let s = part.trim();
            if !s.is_empty() {
                validate_subject(s)?;
                out.push(s.to_string());
            }
        }
        if out.is_empty() {
            return Err(EmqError::invalid("主题列表至少需要包含一个有效主题"));
        }
        Ok(out)
    }
}

/// 创建 JetStream 持久化流（`$JS.API.STREAM.CREATE.<stream>`）。
pub async fn create_stream(
    session: &Arc<NatsSession>,
    stream_name: &str,
    subjects_json: &str,
    max_msgs: Option<i64>,
    max_age_secs: Option<i64>,
) -> Result<(), EmqError> {
    let stream = stream_name.trim();
    validate_js_name("流名称", stream)?;
    let subjects = parse_subjects_list(subjects_json)?;

    let mut cfg = serde_json::Map::new();
    cfg.insert("name".into(), serde_json::Value::String(stream.to_string()));
    cfg.insert(
        "subjects".into(),
        serde_json::Value::Array(subjects.into_iter().map(serde_json::Value::String).collect()),
    );
    cfg.insert("retention".into(), serde_json::Value::String("limits".into()));
    cfg.insert("storage".into(), serde_json::Value::String("file".into()));
    let max_m = match max_msgs {
        Some(v) if v > 0 => v,
        _ => -1,
    };
    cfg.insert("max_msgs".into(), serde_json::Value::Number(max_m.into()));
    let max_age_ns: i64 = match max_age_secs {
        Some(sec) if sec > 0 => sec.saturating_mul(1_000_000_000),
        _ => 0,
    };
    cfg.insert(
        "max_age".into(),
        serde_json::Value::Number(max_age_ns.into()),
    );

    let api_subject = format!("$JS.API.STREAM.CREATE.{stream}");
    let body = serde_json::Value::Object(cfg).to_string();
    let reply = session.request(&api_subject, None, body.as_bytes(), None).await?;
    let parsed: serde_json::Value = serde_json::from_slice(&reply.payload)
        .map_err(|e| EmqError::protocol(format!("解析创建流响应 JSON 失败: {e}")))?;
    check_js_api_error(&parsed)?;
    Ok(())
}

/// 删除 JetStream 流（`$JS.API.STREAM.DELETE.<stream>`）。
pub async fn delete_stream(session: &Arc<NatsSession>, stream_name: &str) -> Result<(), EmqError> {
    let stream = stream_name.trim();
    validate_js_name("流名称", stream)?;
    let api_subject = format!("$JS.API.STREAM.DELETE.{stream}");
    let reply = session.request(&api_subject, None, b"{}", None).await?;
    let parsed: serde_json::Value = serde_json::from_slice(&reply.payload)
        .map_err(|e| EmqError::protocol(format!("解析删除流响应 JSON 失败: {e}")))?;
    check_js_api_error(&parsed)?;
    Ok(())
}

/// JetStream 持久发布，支持 `Nats-Msg-Id` 幂等去重，返回规范化 PubAck JSON `{stream, seq, duplicate}`。
pub async fn jet_publish(
    session: &Arc<NatsSession>,
    subject: &str,
    payload: &[u8],
    msg_id: Option<&str>,
) -> Result<String, EmqError> {
    validate_subject(subject)?;
    let hdrs = match msg_id.map(str::trim).filter(|id| !id.is_empty()) {
        Some(id) => {
            let mut h = NatsHeaders::new();
            h.insert("Nats-Msg-Id", id);
            Some(h)
        }
        None => None,
    };

    let reply = session
        .request(subject, hdrs.as_ref(), payload, None)
        .await?;
    let mut parsed: serde_json::Value = serde_json::from_slice(&reply.payload)
        .map_err(|e| EmqError::protocol(format!("解析 JetStream PubAck 失败: {e}")))?;
    check_js_api_error(&parsed)?;

    // Ensure `{stream, seq, duplicate}` fields are always present cleanly
    if let Some(obj) = parsed.as_object_mut() {
        obj.entry("duplicate".to_string())
            .or_insert(serde_json::Value::Bool(false));
    }
    Ok(parsed.to_string())
}

/// 创建 JetStream 持久化拉取消费者（`$JS.API.CONSUMER.CREATE.<stream>.<durable>`）。
pub async fn create_consumer(
    session: &Arc<NatsSession>,
    stream_name: &str,
    consumer_name: &str,
    filter_subject: Option<&str>,
    max_deliver: Option<i32>,
) -> Result<(), EmqError> {
    let stream = stream_name.trim();
    let durable = consumer_name.trim();
    validate_js_name("流名称", stream)?;
    validate_js_name("消费者名", durable)?;

    let mut cfg = serde_json::Map::new();
    cfg.insert(
        "durable_name".into(),
        serde_json::Value::String(durable.to_string()),
    );
    cfg.insert(
        "ack_policy".into(),
        serde_json::Value::String("explicit".into()),
    );
    cfg.insert(
        "deliver_policy".into(),
        serde_json::Value::String("all".into()),
    );
    if let Some(fs) = filter_subject.map(str::trim).filter(|s| !s.is_empty()) {
        validate_subject(fs)?;
        cfg.insert(
            "filter_subject".into(),
            serde_json::Value::String(fs.to_string()),
        );
    }
    if let Some(md) = max_deliver {
        if md > 0 {
            cfg.insert("max_deliver".into(), serde_json::Value::Number(md.into()));
        }
    }

    let req = serde_json::json!({
        "stream_name": stream,
        "config": serde_json::Value::Object(cfg),
    });
    let api_subject = format!("$JS.API.CONSUMER.CREATE.{stream}.{durable}");
    let reply = session
        .request(&api_subject, None, req.to_string().as_bytes(), None)
        .await?;
    let parsed: serde_json::Value = serde_json::from_slice(&reply.payload)
        .map_err(|e| EmqError::protocol(format!("解析创建消费者响应 JSON 失败: {e}")))?;
    check_js_api_error(&parsed)?;
    Ok(())
}

/// 从 JetStream 持久化消费者拉取单条消息（`$JS.API.CONSUMER.MSG.NEXT.<stream>.<durable>`）。
///
/// 返回 `Ok(Some(msg))` 表示拉取到有效消息；`Ok(None)` 表示在超时窗口内暂无消息（404/408）；
/// 返回 `Err(...)` 表示连接断开、无响应者 (503) 或消费者异常 (400/409)。
pub async fn pull_message(
    session: &Arc<NatsSession>,
    stream_name: &str,
    consumer_name: &str,
    timeout_ms: Option<u64>,
) -> Result<Option<Arc<QueueMessageInner>>, EmqError> {
    let stream = stream_name.trim();
    let durable = consumer_name.trim();
    validate_js_name("流名称", stream)?;
    validate_js_name("消费者名", durable)?;

    let wait_ms = timeout_ms.unwrap_or(5_000).clamp(50, 300_000);
    let expires_ns = wait_ms.saturating_mul(1_000_000);
    let req = serde_json::json!({
        "batch": 1,
        "expires": expires_ns,
        "no_wait": false,
    });

    let api_subject = format!("$JS.API.CONSUMER.MSG.NEXT.{stream}.{durable}");
    let client_wait = Duration::from_millis(wait_ms.saturating_add(500));
    let raw = match session
        .request_pull(&api_subject, req.to_string().as_bytes(), Some(client_wait))
        .await
    {
        Ok(m) => m,
        Err(e) if e.code == -102 => return Ok(None), // client-side wait timeout -> empty pull
        Err(e) => return Err(e),
    };

    if let Some(status) = raw.headers.status {
        let desc = raw.headers.description.as_deref().unwrap_or("");
        match status {
            404 | 408 => return Ok(None),
            503 => return Err(EmqError::no_responders(&api_subject)),
            100 => return Ok(None), // Idle heartbeat
            other => {
                return Err(EmqError::jetstream(
                    other as i32,
                    format!("JetStream 拉取消息返回异常状态 {other}: {desc}"),
                ));
            }
        }
    }

    Ok(Some(Arc::new(QueueMessageInner::from_nats(
        raw,
        Some(Arc::clone(session)),
    ))))
}
