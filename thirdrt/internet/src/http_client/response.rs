//! HTTP 客户端响应快照与响应元数据定义。

use std::collections::HashMap;

use edk::abi::{local_type, DataType};

/// `HTTP客户端响应` 在 `internet` 支持库中的本库类型编号（索引 15，1-based ID 16）。
pub const HTTP_CLIENT_RESP_TYPE: DataType = local_type(15);

pub(super) struct ResponseMeta {
    pub(super) status: u16,
    pub(super) headers: HashMap<String, String>,
    pub(super) final_url: String,
    pub(super) protocol: String,
}

/// 不可变 HTTP 客户端响应快照（`HTTP客户端响应` 底层实现）。
///
/// 全字段只读无锁，支持多协程共享同一 `HTTP客户端` 连接池并发返回，
/// 原始 `body: Vec<u8>` 按原样保存，按需读取 UTF-8 文本、原始二进制字节集或原生 `JSON`。
#[derive(Debug, Default)]
pub struct HttpClientResponseInner {
    pub ok: bool,
    pub status: i32,
    pub body: Vec<u8>,
    pub headers: HashMap<String, String>,
    pub url: String,
    pub protocol: String,
    pub error: String,
}

impl HttpClientResponseInner {
    pub fn new_empty() -> Self {
        Self::default()
    }

    pub(super) fn from_ok(meta: ResponseMeta, body: Vec<u8>) -> Self {
        let status = meta.status as i32;
        Self {
            ok: (200..300).contains(&meta.status),
            status,
            body,
            headers: meta.headers,
            url: meta.final_url,
            protocol: meta.protocol,
            error: String::new(),
        }
    }

    pub fn from_err(url: String, error: String) -> Self {
        Self {
            ok: false,
            status: 0,
            body: Vec::new(),
            headers: HashMap::new(),
            url,
            protocol: String::new(),
            error,
        }
    }

    #[inline]
    pub fn is_ok(&self) -> bool {
        self.ok
    }

    #[inline]
    pub fn status(&self) -> i32 {
        self.status
    }

    pub fn text(&self) -> std::borrow::Cow<'_, str> {
        String::from_utf8_lossy(&self.body)
    }

    #[inline]
    pub fn bytes(&self) -> &[u8] {
        &self.body
    }

    pub fn header(&self, name: &str) -> &str {
        self.headers
            .get(&name.to_ascii_lowercase())
            .map(|s| s.as_str())
            .unwrap_or("")
    }

    pub fn headers_json(&self) -> String {
        let mut obj = serde_json::Map::with_capacity(self.headers.len());
        for (k, v) in &self.headers {
            obj.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        serde_json::Value::Object(obj).to_string()
    }

    #[inline]
    pub fn url(&self) -> &str {
        &self.url
    }

    #[inline]
    pub fn protocol(&self) -> &str {
        &self.protocol
    }

    #[inline]
    pub fn error(&self) -> &str {
        &self.error
    }
}
