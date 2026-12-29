//! 纯 Rust 异步 RESP2 / RESP3 协议编解码器、JSON 视图转换与 Pub/Sub 通配符匹配引擎。

use bytes::{BufMut, BytesMut};
use serde_json::{Map, Value};
use tokio::io::{AsyncBufRead, AsyncBufReadExt, AsyncReadExt};

const MAX_RESP_DEPTH: usize = 64;
const MAX_BULK_BYTES: usize = 512 * 1024 * 1024; // 512 MiB (Redis string limit)

#[derive(Clone, Debug)]
pub struct RedisError {
    pub code: i32,
    pub message: String,
    pub is_io: bool,
}

impl RedisError {
    pub fn io(msg: impl Into<String>) -> Self {
        Self {
            code: -1,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn timeout(msg: impl Into<String>) -> Self {
        Self {
            code: -2,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn protocol(msg: impl Into<String>) -> Self {
        Self {
            code: -3,
            message: msg.into(),
            is_io: true,
        }
    }

    pub fn server(msg: impl Into<String>) -> Self {
        Self {
            code: -4,
            message: msg.into(),
            is_io: false,
        }
    }

    pub fn invalid(msg: impl Into<String>) -> Self {
        Self {
            code: -5,
            message: msg.into(),
            is_io: false,
        }
    }
}

impl core::fmt::Display for RedisError {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.write_str(&self.message)
    }
}

impl std::error::Error for RedisError {}

#[derive(Clone, Debug, PartialEq)]
pub enum RespValue {
    SimpleString(String),
    Error(String),
    Integer(i64),
    BulkString(Vec<u8>),
    Null,
    Array(Vec<RespValue>),
    // RESP3 extensions
    Boolean(bool),
    Double(f64),
    BigNumber(String),
    BulkError(String),
    VerbatimString(String),
    Map(Vec<(RespValue, RespValue)>),
    Set(Vec<RespValue>),
    Push(Vec<RespValue>),
}

impl RespValue {
    pub fn is_null(&self) -> bool {
        matches!(self, RespValue::Null)
    }

    pub fn is_ok(&self) -> bool {
        match self {
            RespValue::SimpleString(s) => s.eq_ignore_ascii_case("OK"),
            RespValue::BulkString(b) => b.eq_ignore_ascii_case(b"OK"),
            RespValue::Boolean(b) => *b,
            _ => false,
        }
    }

    pub fn into_error_checked(self) -> Result<RespValue, RedisError> {
        match self {
            RespValue::Error(e) | RespValue::BulkError(e) => Err(RedisError::server(e)),
            other => Ok(other),
        }
    }

    pub fn as_i64(&self) -> Option<i64> {
        match self {
            RespValue::Integer(n) => Some(*n),
            RespValue::Boolean(b) => Some(if *b { 1 } else { 0 }),
            RespValue::SimpleString(s) | RespValue::BigNumber(s) => s.trim().parse::<i64>().ok(),
            RespValue::BulkString(b) => std::str::from_utf8(b).ok()?.trim().parse::<i64>().ok(),
            _ => None,
        }
    }

    pub fn as_f64(&self) -> Option<f64> {
        match self {
            RespValue::Double(v) => Some(*v),
            RespValue::Integer(n) => Some(*n as f64),
            RespValue::SimpleString(s) | RespValue::BigNumber(s) => s.trim().parse::<f64>().ok(),
            RespValue::BulkString(b) => std::str::from_utf8(b).ok()?.trim().parse::<f64>().ok(),
            _ => None,
        }
    }

    pub fn as_string_lossy(&self) -> Option<String> {
        match self {
            RespValue::Null => None,
            RespValue::SimpleString(s)
            | RespValue::BigNumber(s)
            | RespValue::VerbatimString(s) => Some(s.clone()),
            RespValue::BulkString(b) => Some(String::from_utf8_lossy(b).into_owned()),
            RespValue::Integer(n) => Some(n.to_string()),
            RespValue::Double(v) => Some(v.to_string()),
            RespValue::Boolean(b) => Some(if *b { "true" } else { "false" }.to_string()),
            _ => None,
        }
    }

    pub fn into_bytes(self) -> Option<Vec<u8>> {
        match self {
            RespValue::Null => None,
            RespValue::BulkString(b) => Some(b),
            RespValue::SimpleString(s)
            | RespValue::BigNumber(s)
            | RespValue::VerbatimString(s) => Some(s.into_bytes()),
            RespValue::Integer(n) => Some(n.to_string().into_bytes()),
            RespValue::Double(v) => Some(v.to_string().into_bytes()),
            RespValue::Boolean(b) => Some((if b { "true" } else { "false" }).as_bytes().to_vec()),
            _ => None,
        }
    }

    pub fn to_json(&self) -> Value {
        match self {
            RespValue::Null => Value::Null,
            RespValue::Boolean(b) => Value::Bool(*b),
            RespValue::Integer(n) => Value::Number((*n).into()),
            RespValue::Double(f) => serde_json::Number::from_f64(*f)
                .map(Value::Number)
                .unwrap_or_else(|| Value::String(f.to_string())),
            RespValue::SimpleString(s)
            | RespValue::BigNumber(s)
            | RespValue::VerbatimString(s) => Value::String(s.clone()),
            RespValue::BulkString(b) => Value::String(String::from_utf8_lossy(b).into_owned()),
            RespValue::Error(e) | RespValue::BulkError(e) => {
                let mut m = Map::new();
                m.insert("error".to_string(), Value::String(e.clone()));
                Value::Object(m)
            }
            RespValue::Array(items) | RespValue::Set(items) | RespValue::Push(items) => {
                Value::Array(items.iter().map(RespValue::to_json).collect())
            }
            RespValue::Map(pairs) => {
                let mut m = Map::with_capacity(pairs.len());
                for (k, v) in pairs {
                    let key = k.as_string_lossy().unwrap_or_default();
                    m.insert(key, v.to_json());
                }
                Value::Object(m)
            }
        }
    }

    /// 将 `HGETALL` 返回的 RESP2 偶数扁平数组或 RESP3 Map 转为 JSON 对象文本。
    pub fn to_hash_json_string(&self) -> String {
        let mut obj = Map::new();
        match self {
            RespValue::Map(pairs) => {
                for (k, v) in pairs {
                    let key = k.as_string_lossy().unwrap_or_default();
                    let val = v.as_string_lossy().unwrap_or_default();
                    obj.insert(key, Value::String(val));
                }
            }
            RespValue::Array(items) => {
                let mut it = items.iter();
                while let Some(k) = it.next() {
                    let key = k.as_string_lossy().unwrap_or_default();
                    let val = it
                        .next()
                        .and_then(RespValue::as_string_lossy)
                        .unwrap_or_default();
                    obj.insert(key, Value::String(val));
                }
            }
            _ => {}
        }
        serde_json::to_string(&Value::Object(obj)).unwrap_or_else(|_| "{}".to_string())
    }

    /// 将数组 / Set 结果转为 JSON 字符串数组文本（如 `LRANGE`、`SMEMBERS`、`ZRANGE`）。
    pub fn to_string_array_json(&self) -> String {
        let arr: Vec<Value> = match self {
            RespValue::Array(items) | RespValue::Set(items) => items
                .iter()
                .map(|v| Value::String(v.as_string_lossy().unwrap_or_default()))
                .collect(),
            _ => Vec::new(),
        };
        serde_json::to_string(&Value::Array(arr)).unwrap_or_else(|_| "[]".to_string())
    }
}

/// 编码单条 Redis 命令为 RESP 数组帧：`*N\r\n$len\r\narg\r\n...`
pub fn encode_command(args: &[&[u8]], out: &mut BytesMut) {
    out.put_u8(b'*');
    out.put_slice(args.len().to_string().as_bytes());
    out.put_slice(b"\r\n");
    for arg in args {
        out.put_u8(b'$');
        out.put_slice(arg.len().to_string().as_bytes());
        out.put_slice(b"\r\n");
        out.put_slice(arg);
        out.put_slice(b"\r\n");
    }
}

pub fn encode_command_owned(args: &[Vec<u8>], out: &mut BytesMut) {
    out.put_u8(b'*');
    out.put_slice(args.len().to_string().as_bytes());
    out.put_slice(b"\r\n");
    for arg in args {
        out.put_u8(b'$');
        out.put_slice(arg.len().to_string().as_bytes());
        out.put_slice(b"\r\n");
        out.put_slice(arg);
        out.put_slice(b"\r\n");
    }
}

async fn read_crlf_line<R: AsyncBufRead + Unpin>(reader: &mut R) -> Result<Vec<u8>, RedisError> {
    let mut line = Vec::with_capacity(64);
    let n = reader
        .read_until(b'\n', &mut line)
        .await
        .map_err(|e| RedisError::io(format!("读取 RESP 响应失败: {e}")))?;
    if n == 0 {
        return Err(RedisError::io("Redis 连接已断开 (EOF)"));
    }
    if line.ends_with(b"\n") {
        line.pop();
        if line.ends_with(b"\r") {
            line.pop();
        }
    }
    Ok(line)
}

pub async fn read_resp_value<R: AsyncBufRead + Unpin + Send>(
    reader: &mut R,
) -> Result<RespValue, RedisError> {
    read_resp_value_depth(reader, 0).await
}

fn read_resp_value_depth<'a, R: AsyncBufRead + Unpin + 'a>(
    reader: &'a mut R,
    depth: usize,
) -> std::pin::Pin<Box<dyn std::future::Future<Output = Result<RespValue, RedisError>> + Send + 'a>>
where
    R: Send,
{
    Box::pin(async move {
        if depth > MAX_RESP_DEPTH {
            return Err(RedisError::protocol("RESP 嵌套层数超出限制"));
        }
        loop {
            let line = read_crlf_line(reader).await?;
            if line.is_empty() {
                return Err(RedisError::protocol("收到空的 RESP 帧头"));
            }
            let prefix = line[0];
            let body = &line[1..];
            let body_str = || String::from_utf8_lossy(body).into_owned();

            match prefix {
                b'+' => return Ok(RespValue::SimpleString(body_str())),
                b'-' => return Ok(RespValue::Error(body_str())),
                b':' => {
                    let s = body_str();
                    let v = s
                        .trim()
                        .parse::<i64>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP 整数: {s}")))?;
                    return Ok(RespValue::Integer(v));
                }
                b'$' => {
                    let s = body_str();
                    let len = s
                        .trim()
                        .parse::<isize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP Bulk 长度: {s}")))?;
                    if len < 0 {
                        return Ok(RespValue::Null);
                    }
                    let ulen = len as usize;
                    if ulen > MAX_BULK_BYTES {
                        return Err(RedisError::protocol(format!(
                            "RESP Bulk 字符串过大: {ulen} bytes"
                        )));
                    }
                    let mut buf = vec![0u8; ulen];
                    reader
                        .read_exact(&mut buf)
                        .await
                        .map_err(|e| RedisError::io(format!("读取 RESP Bulk 数据失败: {e}")))?;
                    let mut crlf = [0u8; 2];
                    reader
                        .read_exact(&mut crlf)
                        .await
                        .map_err(|e| RedisError::io(format!("读取 RESP Bulk 结尾 CRLF 失败: {e}")))?;
                    return Ok(RespValue::BulkString(buf));
                }
                b'*' => {
                    let s = body_str();
                    let count = s
                        .trim()
                        .parse::<isize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP 数组长度: {s}")))?;
                    if count < 0 {
                        return Ok(RespValue::Null);
                    }
                    let ucount = count as usize;
                    let mut items = Vec::with_capacity(ucount.min(1024));
                    for _ in 0..ucount {
                        items.push(read_resp_value_depth(reader, depth + 1).await?);
                    }
                    return Ok(RespValue::Array(items));
                }
                // ---- RESP3 types ----
                b'_' => return Ok(RespValue::Null),
                b'#' => {
                    let b = match body {
                        b"t" | b"T" => true,
                        b"f" | b"F" => false,
                        _ => {
                            return Err(RedisError::protocol(format!(
                                "无效的 RESP3 布尔值: {}",
                                body_str()
                            )))
                        }
                    };
                    return Ok(RespValue::Boolean(b));
                }
                b',' => {
                    let s = body_str();
                    let trimmed = s.trim();
                    let f = if trimmed.eq_ignore_ascii_case("inf") {
                        f64::INFINITY
                    } else if trimmed.eq_ignore_ascii_case("-inf") {
                        f64::NEG_INFINITY
                    } else if trimmed.eq_ignore_ascii_case("nan") {
                        f64::NAN
                    } else {
                        trimmed
                            .parse::<f64>()
                            .map_err(|_| RedisError::protocol(format!("无效的 RESP3 浮点数: {s}")))?
                    };
                    return Ok(RespValue::Double(f));
                }
                b'(' => return Ok(RespValue::BigNumber(body_str())),
                b'!' | b'=' => {
                    let s = body_str();
                    let len = s
                        .trim()
                        .parse::<isize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP3 块长度: {s}")))?;
                    if len < 0 {
                        return Ok(RespValue::Null);
                    }
                    let ulen = len as usize;
                    if ulen > MAX_BULK_BYTES {
                        return Err(RedisError::protocol("RESP3 块数据过大"));
                    }
                    let mut buf = vec![0u8; ulen];
                    reader
                        .read_exact(&mut buf)
                        .await
                        .map_err(|e| RedisError::io(format!("读取 RESP3 块失败: {e}")))?;
                    let mut crlf = [0u8; 2];
                    reader
                        .read_exact(&mut crlf)
                        .await
                        .map_err(|e| RedisError::io(format!("读取 RESP3 CRLF 失败: {e}")))?;
                    let text = String::from_utf8_lossy(&buf).into_owned();
                    if prefix == b'!' {
                        return Ok(RespValue::BulkError(text));
                    } else {
                        // Verbatim string has 4-byte format prefix like "txt:"
                        let content = if text.len() >= 4 && text.as_bytes()[3] == b':' {
                            text[4..].to_string()
                        } else {
                            text
                        };
                        return Ok(RespValue::VerbatimString(content));
                    }
                }
                b'%' => {
                    let s = body_str();
                    let count = s
                        .trim()
                        .parse::<isize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP3 Map 长度: {s}")))?;
                    if count < 0 {
                        return Ok(RespValue::Null);
                    }
                    let ucount = count as usize;
                    let mut pairs = Vec::with_capacity(ucount.min(512));
                    for _ in 0..ucount {
                        let k = read_resp_value_depth(reader, depth + 1).await?;
                        let v = read_resp_value_depth(reader, depth + 1).await?;
                        pairs.push((k, v));
                    }
                    return Ok(RespValue::Map(pairs));
                }
                b'~' | b'>' => {
                    let s = body_str();
                    let count = s
                        .trim()
                        .parse::<isize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP3 集合/推送长度: {s}")))?;
                    if count < 0 {
                        return Ok(RespValue::Null);
                    }
                    let ucount = count as usize;
                    let mut items = Vec::with_capacity(ucount.min(512));
                    for _ in 0..ucount {
                        items.push(read_resp_value_depth(reader, depth + 1).await?);
                    }
                    return Ok(if prefix == b'~' {
                        RespValue::Set(items)
                    } else {
                        RespValue::Push(items)
                    });
                }
                b'|' => {
                    // RESP3 out-of-band attribute map: consume and continue reading actual value.
                    let s = body_str();
                    let count = s
                        .trim()
                        .parse::<usize>()
                        .map_err(|_| RedisError::protocol(format!("无效的 RESP3 属性长度: {s}")))?;
                    for _ in 0..count {
                        let _ = read_resp_value_depth(reader, depth + 1).await?;
                        let _ = read_resp_value_depth(reader, depth + 1).await?;
                    }
                    continue;
                }
                other => {
                    return Err(RedisError::protocol(format!(
                        "未知的 RESP 帧前缀字节: 0x{other:02X}"
                    )));
                }
            }
        }
    })
}

/// Redis 风格通配符匹配（用于 `PSUBSCRIBE` / `KEYS`：`*`、`?`、`[abc]`、`[a-z]`、`[^a]`、`\` 转义）。
pub fn glob_match(pattern: &str, text: &str) -> bool {
    let p: Vec<char> = pattern.chars().collect();
    let t: Vec<char> = text.chars().collect();
    glob_match_slice(&p, &t)
}

fn glob_match_slice(p: &[char], t: &[char]) -> bool {
    let (mut pi, mut ti) = (0usize, 0usize);
    while pi < p.len() {
        match p[pi] {
            '*' => {
                while pi < p.len() && p[pi] == '*' {
                    pi += 1;
                }
                if pi == p.len() {
                    return true;
                }
                for next_ti in ti..=t.len() {
                    if glob_match_slice(&p[pi..], &t[next_ti..]) {
                        return true;
                    }
                }
                return false;
            }
            '?' => {
                if ti >= t.len() {
                    return false;
                }
                pi += 1;
                ti += 1;
            }
            '\\' => {
                pi += 1;
                if pi >= p.len() || ti >= t.len() || p[pi] != t[ti] {
                    return false;
                }
                pi += 1;
                ti += 1;
            }
            '[' => {
                if ti >= t.len() {
                    return false;
                }
                pi += 1;
                let neg = if pi < p.len() && (p[pi] == '^' || p[pi] == '!') {
                    pi += 1;
                    true
                } else {
                    false
                };
                let ch = t[ti];
                let mut matched = false;
                let mut closed = false;
                while pi < p.len() {
                    if p[pi] == ']' {
                        pi += 1;
                        closed = true;
                        break;
                    }
                    let start = if p[pi] == '\\' && pi + 1 < p.len() {
                        pi += 1;
                        p[pi]
                    } else {
                        p[pi]
                    };
                    if pi + 2 < p.len() && p[pi + 1] == '-' && p[pi + 2] != ']' {
                        let end = p[pi + 2];
                        if ch >= start && ch <= end {
                            matched = true;
                        }
                        pi += 3;
                    } else {
                        if ch == start {
                            matched = true;
                        }
                        pi += 1;
                    }
                }
                if !closed {
                    return false;
                }
                if matched == neg {
                    return false;
                }
                ti += 1;
            }
            c => {
                if ti >= t.len() || c != t[ti] {
                    return false;
                }
                pi += 1;
                ti += 1;
            }
        }
    }
    ti == t.len()
}

/// 将 JSON 数组（如 `["SET", "k", 123]`）解析为 Redis 命令字节参数列表。
pub fn parse_json_command(json_str: &str) -> Result<Vec<Vec<u8>>, RedisError> {
    let v: Value = serde_json::from_str(json_str)
        .map_err(|e| RedisError::invalid(format!("命令 JSON 解析失败: {e}")))?;
    value_to_command_args(&v)
}

/// 将 JSON 二维数组（如 `[["SET","a","1"],["GET","a"]]`）解析为管道命令列表。
pub fn parse_json_pipeline(json_str: &str) -> Result<Vec<Vec<Vec<u8>>>, RedisError> {
    let v: Value = serde_json::from_str(json_str)
        .map_err(|e| RedisError::invalid(format!("管道 JSON 解析失败: {e}")))?;
    let Some(arr) = v.as_array() else {
        return Err(RedisError::invalid("管道命令列表必须为 JSON 数组"));
    };
    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        out.push(value_to_command_args(item)?);
    }
    Ok(out)
}

fn value_to_command_args(v: &Value) -> Result<Vec<Vec<u8>>, RedisError> {
    let Some(arr) = v.as_array() else {
        return Err(RedisError::invalid("单条 Redis 命令必须为 JSON 数组"));
    };
    if arr.is_empty() {
        return Err(RedisError::invalid("Redis 命令数组不能为空"));
    }
    let mut args = Vec::with_capacity(arr.len());
    for elem in arr {
        match elem {
            Value::String(s) => args.push(s.as_bytes().to_vec()),
            Value::Number(n) => args.push(n.to_string().into_bytes()),
            Value::Bool(b) => args.push((if *b { "true" } else { "false" }).as_bytes().to_vec()),
            Value::Null => args.push(Vec::new()),
            other => args.push(
                serde_json::to_string(other)
                    .unwrap_or_default()
                    .into_bytes(),
            ),
        }
    }
    Ok(args)
}
