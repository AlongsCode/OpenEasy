//! 基于 reqwest/rustls 的 HTTP/1.1 + HTTP/2 客户端（HTTP客户端）。

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;
use std::collections::HashMap;
use std::path::Path;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use edk::abi::{local_type, AsyncVTable, DataType, MDataInf};
use futures_util::StreamExt;
use reqwest::cookie::Jar;
use reqwest::header::{HeaderMap, HeaderName, HeaderValue};
use reqwest::redirect::Policy;
use reqwest::{Client, Method, Version};
use tokio::io::AsyncWriteExt;

use crate::runtime::{
    encode_json_to_form_urlencoded, ensure_rustls_provider, parse_header_pairs, tokio_rt, BodyKind,
};

/// `HTTP客户端响应` 在 `internet` 支持库中的本库类型编号（索引 15，1-based ID 16）。
pub const HTTP_CLIENT_RESP_TYPE: DataType = local_type(15);

/// 不可变 HTTP 客户端响应快照（`HTTP客户端响应` 底层实现）。
///
/// 全字段只读无锁，支持多协程共享同一 `HTTP客户端` 连接池并发返回，
/// 原始 `body: Vec<u8>` 零转义保存，按需读取 UTF-8 文本、原始二进制字节集或原生 `JSON`。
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

    fn from_ok(meta: ResponseMeta, body: Vec<u8>) -> Self {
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

#[derive(Debug)]
pub struct HttpClientState {
    pub timeout_ms: u64,
    pub default_headers: Arc<HashMap<String, String>>,
    pub proxy_url: String,
    pub follow_redirects: bool,
    pub max_redirects: usize,
    pub insecure_tls: bool,
    pub cookies_enabled: bool,
    pub user_agent: String,
    pub cookie_jar: Arc<Jar>,
    pub cached_client: Option<Client>,
    pub last_status: i32,
    pub last_headers: HashMap<String, String>,
    pub last_url: String,
    pub last_protocol: String,
    pub last_error: String,
}

impl Default for HttpClientState {
    fn default() -> Self {
        Self {
            timeout_ms: 15_000,
            default_headers: Arc::new(HashMap::new()),
            proxy_url: String::new(),
            follow_redirects: true,
            max_redirects: 10,
            insecure_tls: false,
            cookies_enabled: true,
            user_agent: "enet/2.0 (OpenEasyCore)".to_string(),
            cookie_jar: Arc::new(Jar::default()),
            cached_client: None,
            last_status: 0,
            last_headers: HashMap::new(),
            last_url: String::new(),
            last_protocol: String::new(),
            last_error: String::new(),
        }
    }
}

pub struct HttpClientInner {
    pub state: Mutex<HttpClientState>,
}

impl HttpClientInner {
    pub fn new() -> Self {
        ensure_rustls_provider();
        Self {
            state: Mutex::new(HttpClientState::default()),
        }
    }

    pub fn set_timeout(&self, ms: i32) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.timeout_ms = ms.max(100) as u64;
        st.cached_client = None;
    }

    pub fn set_default_header(&self, name: &str, value: &str) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        Arc::make_mut(&mut st.default_headers).insert(name.to_string(), value.to_string());
    }

    pub fn set_proxy(&self, proxy_url: &str) -> bool {
        let trimmed = proxy_url.trim();
        if !trimmed.is_empty() && reqwest::Proxy::all(trimmed).is_err() {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.last_error = format!("无效代理地址: {trimmed}");
            return false;
        }
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.proxy_url = trimmed.to_string();
        st.cached_client = None;
        true
    }

    pub fn set_follow_redirects(&self, enabled: bool, max_redirects: usize) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.follow_redirects = enabled;
        st.max_redirects = max_redirects.clamp(1, 50);
        st.cached_client = None;
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.insecure_tls = insecure;
        st.cached_client = None;
    }

    pub fn enable_cookies(&self, enabled: bool) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.cookies_enabled = enabled;
        st.cached_client = None;
    }

    pub fn clear_cookies(&self) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.cookie_jar = Arc::new(Jar::default());
        st.cached_client = None;
    }

    pub fn set_user_agent(&self, ua: &str) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.user_agent = ua.to_string();
        st.cached_client = None;
    }

    pub fn last_status(&self) -> i32 {
        self.state.lock().unwrap_or_else(|e| e.into_inner()).last_status
    }

    pub fn last_header(&self, name: &str) -> String {
        self.state
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_headers
            .get(&name.to_ascii_lowercase())
            .cloned()
            .unwrap_or_default()
    }

    pub fn last_headers_json(&self) -> String {
        let st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        let mut obj = serde_json::Map::new();
        for (k, v) in &st.last_headers {
            obj.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        serde_json::Value::Object(obj).to_string()
    }

    pub fn last_url(&self) -> String {
        self.state.lock().unwrap_or_else(|e| e.into_inner()).last_url.clone()
    }

    pub fn last_protocol(&self) -> String {
        self.state
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_protocol
            .clone()
    }

    pub fn last_error(&self) -> String {
        self.state.lock().unwrap_or_else(|e| e.into_inner()).last_error.clone()
    }

    fn get_or_build_client(
        &self,
    ) -> Result<(Client, Arc<HashMap<String, String>>, Duration), String> {
        ensure_rustls_provider();
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        let timeout = Duration::from_millis(st.timeout_ms);
        let defaults = Arc::clone(&st.default_headers);
        if let Some(cli) = &st.cached_client {
            return Ok((cli.clone(), defaults, timeout));
        }

        let mut builder = Client::builder()
            .timeout(timeout)
            .connect_timeout(timeout.min(Duration::from_secs(30)))
            .tcp_nodelay(true)
            .danger_accept_invalid_certs(st.insecure_tls);

        if !st.user_agent.is_empty() {
            builder = builder.user_agent(st.user_agent.clone());
        }
        if st.follow_redirects {
            builder = builder.redirect(Policy::limited(st.max_redirects));
        } else {
            builder = builder.redirect(Policy::none());
        }
        if st.cookies_enabled {
            builder = builder.cookie_provider(Arc::clone(&st.cookie_jar));
        }
        if !st.proxy_url.is_empty() {
            let proxy = reqwest::Proxy::all(&st.proxy_url).map_err(|e| e.to_string())?;
            builder = builder.proxy(proxy);
        } else {
            builder = builder.no_proxy();
        }

        let cli = builder.build().map_err(|e| e.to_string())?;
        st.cached_client = Some(cli.clone());
        Ok((cli, defaults, timeout))
    }

    fn record_response(&self, meta: ResponseMeta) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.last_status = meta.status as i32;
        st.last_headers = meta.headers;
        st.last_url = meta.final_url;
        st.last_protocol = meta.protocol;
        st.last_error.clear();
    }

    fn record_error(&self, err: String) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.last_status = 0;
        st.last_headers.clear();
        st.last_protocol.clear();
        st.last_error = err;
    }

    pub fn request_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: &str,
        content_type: &str,
        extra_headers: &str,
    ) -> String {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Text };
        self.request_payload_sync(method, url, body.as_bytes().to_vec(), kind, content_type, extra_headers)
    }

    pub fn request_payload_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> String {
        let bytes = self.request_payload_bin_sync(method, url, body, body_kind, content_type, extra_headers);
        String::from_utf8_lossy(&bytes).into_owned()
    }

    pub fn request_bin_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> Vec<u8> {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_payload_bin_sync(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_payload_bin_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> Vec<u8> {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                self.record_error(e);
                return Vec::new();
            }
        };
        let res = tokio_rt().block_on(execute_reqwest(
            cli,
            method.to_string(),
            url.to_string(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok((meta, bytes)) => {
                self.record_response(meta);
                bytes
            }
            Err(e) => {
                self.record_error(e);
                Vec::new()
            }
        }
    }

    pub fn head_sync(self: &Arc<Self>, url: &str, extra_headers: &str) -> i32 {
        let _ = self.request_payload_bin_sync("HEAD", url, Vec::new(), BodyKind::Empty, "", extra_headers);
        self.last_status()
    }

    pub fn request_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: &str,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Text };
        self.request_payload_async(method, url, body.as_bytes().to_vec(), kind, content_type, extra_headers)
    }

    pub fn request_payload_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            false,
        )
    }

    pub fn request_bin_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_payload_bin_async(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_payload_bin_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            true,
        )
    }

    /// 同步发送 HTTP/HTTPS 请求并直接返回独立的 `HTTP客户端响应` 对象（零状态串值，支持文本/字节集/JSON/响应头；
    /// 传输层失败时 `是否成功() = 假`、`取状态码() = 0`、`取错误()` 包含详细原因）。
    pub fn request_response_sync(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> Arc<HttpClientResponseInner> {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_response_sync_kind(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_response_sync_kind(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> Arc<HttpClientResponseInner> {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                return Arc::new(HttpClientResponseInner::from_err(url.to_string(), e));
            }
        };
        let url_owned = url.to_string();
        let res = tokio_rt().block_on(execute_reqwest_classified(
            cli,
            method.to_string(),
            url_owned.clone(),
            body,
            body_kind,
            content_type.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok((meta, bytes)) => Arc::new(HttpClientResponseInner::from_ok(meta, bytes)),
            Err((_code, msg)) => Arc::new(HttpClientResponseInner::from_err(url_owned, msg)),
        }
    }

    /// 并发安全的非阻塞异步 HTTP/HTTPS 请求（`@异步 + @可错误`）：
    /// - 收到服务器 HTTP 响应（含 2xx / 4xx / 5xx）时正常返回独立 `HTTP客户端响应` 对象，不改写共享 `last_*` 状态；
    /// - 发生超时（408）、连接/DNS/TLS 失败（503）、无效 URL（400）等传输层异常时自动触发 `.出错`，绝不静默吞错。
    pub fn request_response_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let kind = if body.is_empty() { BodyKind::Empty } else { BodyKind::Binary };
        self.request_response_async_kind(method, url, body, kind, content_type, extra_headers)
    }

    pub fn request_response_async_kind(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let method = method.to_string();
        let url_orig = url.to_string();
        let content_type = content_type.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let result = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_reqwest_classified(
                        cli,
                        method,
                        url_orig,
                        body,
                        body_kind,
                        content_type,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err((400, format!("初始化 HTTP 客户端失败: {e}"))),
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                match result {
                    Ok((meta, bytes)) => {
                        let resp_arc = Arc::new(HttpClientResponseInner::from_ok(meta, bytes));
                        unsafe {
                            complete_arc_compound_task(
                                avt2,
                                task_id,
                                HTTP_CLIENT_RESP_TYPE,
                                resp_arc,
                            );
                        }
                    }
                    Err((code, msg)) => {
                        let src = "HTTP客户端.异步请求响应";
                        unsafe {
                            (avt2.complete_error)(
                                task_id,
                                code,
                                msg.as_ptr(),
                                msg.len(),
                                src.as_ptr(),
                                src.len(),
                            );
                        }
                    }
                }
            }
        });
        task_id
    }

    #[allow(clippy::too_many_arguments)]
    fn spawn_async_request(
        self: &Arc<Self>,
        method: String,
        url: String,
        body: Vec<u8>,
        body_kind: BodyKind,
        content_type: String,
        extra_headers: String,
        as_bin: bool,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        tokio_rt().spawn(async move {
            let result = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_reqwest(
                        cli,
                        method,
                        url,
                        body,
                        body_kind,
                        content_type,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err(e),
            };
            let bytes = match result {
                Ok((meta, b)) => {
                    client_inner.record_response(meta);
                    b
                }
                Err(e) => {
                    client_inner.record_error(e);
                    Vec::new()
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    if as_bin {
                        (avt2.complete_bin)(task_id, bytes.as_ptr(), bytes.len());
                    } else {
                        let s = String::from_utf8_lossy(&bytes);
                        (avt2.complete_text_utf8)(task_id, s.as_ptr(), s.len());
                    }
                }
            }
        });
        task_id
    }

    pub fn upload_file_sync(
        self: &Arc<Self>,
        url: &str,
        field_name: &str,
        file_path: &str,
        extra_form_json: &str,
        extra_headers: &str,
    ) -> String {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                self.record_error(e);
                return String::new();
            }
        };
        let res = tokio_rt().block_on(execute_upload_file(
            cli,
            url.to_string(),
            field_name.to_string(),
            file_path.to_string(),
            extra_form_json.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok((meta, text)) => {
                self.record_response(meta);
                text
            }
            Err(e) => {
                self.record_error(e);
                String::new()
            }
        }
    }

    pub fn upload_file_async(
        self: &Arc<Self>,
        url: &str,
        field_name: &str,
        file_path: &str,
        extra_form_json: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let url = url.to_string();
        let field_name = field_name.to_string();
        let file_path = file_path.to_string();
        let extra_form_json = extra_form_json.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let res = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_upload_file(
                        cli,
                        url,
                        field_name,
                        file_path,
                        extra_form_json,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err(e),
            };
            let text = match res {
                Ok((meta, t)) => {
                    client_inner.record_response(meta);
                    t
                }
                Err(e) => {
                    client_inner.record_error(e);
                    String::new()
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_text_utf8)(task_id, text.as_ptr(), text.len());
                }
            }
        });
        task_id
    }

    pub fn download_file_sync(
        self: &Arc<Self>,
        url: &str,
        save_path: &str,
        extra_headers: &str,
    ) -> bool {
        let (cli, defaults, timeout) = match self.get_or_build_client() {
            Ok(v) => v,
            Err(e) => {
                self.record_error(e);
                return false;
            }
        };
        let res = tokio_rt().block_on(execute_download_file(
            cli,
            url.to_string(),
            save_path.to_string(),
            extra_headers.to_string(),
            defaults,
            timeout,
        ));
        match res {
            Ok(meta) => {
                let ok = (200..300).contains(&meta.status);
                self.record_response(meta);
                ok
            }
            Err(e) => {
                self.record_error(e);
                false
            }
        }
    }

    pub fn download_file_async(
        self: &Arc<Self>,
        url: &str,
        save_path: &str,
        extra_headers: &str,
    ) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let client_inner = Arc::clone(self);
        let url = url.to_string();
        let save_path = save_path.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let res = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_download_file(cli, url, save_path, extra_headers, defaults, timeout).await
                }
                Err(e) => Err(e),
            };
            let ok_i64 = match res {
                Ok(meta) => {
                    let ok = (200..300).contains(&meta.status);
                    client_inner.record_response(meta);
                    if ok { 1 } else { 0 }
                }
                Err(e) => {
                    client_inner.record_error(e);
                    0
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_i64)(task_id, ok_i64);
                }
            }
        });
        task_id
    }
}

struct ResponseMeta {
    status: u16,
    headers: HashMap<String, String>,
    final_url: String,
    protocol: String,
}

fn extract_meta(resp: &reqwest::Response) -> ResponseMeta {
    let mut hdrs = HashMap::new();
    for (k, v) in resp.headers() {
        if let Ok(s) = v.to_str() {
            let lk = k.as_str().to_ascii_lowercase();
            hdrs.entry(lk)
                .and_modify(|e: &mut String| {
                    e.push_str(", ");
                    e.push_str(s);
                })
                .or_insert_with(|| s.to_string());
        }
    }
    let protocol = match resp.version() {
        Version::HTTP_10 => "HTTP/1.0",
        Version::HTTP_11 => "HTTP/1.1",
        Version::HTTP_2 => "HTTP/2.0",
        Version::HTTP_3 => "HTTP/3.0",
        _ => "HTTP/1.1",
    }
    .to_string();
    ResponseMeta {
        status: resp.status().as_u16(),
        headers: hdrs,
        final_url: resp.url().to_string(),
        protocol,
    }
}

unsafe fn complete_arc_compound_task<T>(
    avt: &AsyncVTable,
    tid: i64,
    type_id: DataType,
    val: Arc<T>,
) {
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        out.value.compound_data = box_ptr as *mut c_void;
    }
    (avt.complete_mdata)(tid, &out);
}

fn build_header_map(
    defaults: &HashMap<String, String>,
    content_type: &str,
    extra_headers: &str,
) -> HeaderMap {
    if defaults.is_empty() && content_type.is_empty() && extra_headers.is_empty() {
        return HeaderMap::new();
    }
    let mut map = HeaderMap::with_capacity(defaults.len() + 4);
    for (k, v) in defaults {
        if let (Ok(hn), Ok(hv)) = (
            HeaderName::from_bytes(k.as_bytes()),
            HeaderValue::from_str(v),
        ) {
            map.insert(hn, hv);
        }
    }
    if !content_type.is_empty() {
        if let Ok(hv) = HeaderValue::from_str(content_type) {
            map.insert(reqwest::header::CONTENT_TYPE, hv);
        }
    }
    for (k, v) in parse_header_pairs(extra_headers) {
        if let (Ok(hn), Ok(hv)) = (
            HeaderName::from_bytes(k.as_bytes()),
            HeaderValue::from_str(&v),
        ) {
            map.insert(hn, hv);
        }
    }
    map
}

fn is_form_urlencoded_ct(ct: &str) -> bool {
    let main = ct.split(';').next().unwrap_or("").trim();
    main.eq_ignore_ascii_case("application/x-www-form-urlencoded")
}

fn prepare_headers_and_body(
    defaults: &HashMap<String, String>,
    content_type: &str,
    extra_headers: &str,
    mut body: Vec<u8>,
    body_kind: BodyKind,
) -> (HeaderMap, Vec<u8>) {
    let mut hdrs = build_header_map(defaults, content_type, extra_headers);
    if !body.is_empty() {
        if !hdrs.contains_key(reqwest::header::CONTENT_TYPE) {
            let inferred = match body_kind {
                BodyKind::Json => Some("application/json; charset=utf-8"),
                BodyKind::Text => Some("text/plain; charset=utf-8"),
                BodyKind::Binary => Some("application/octet-stream"),
                BodyKind::Empty => None,
            };
            if let Some(ct) = inferred {
                hdrs.insert(reqwest::header::CONTENT_TYPE, HeaderValue::from_static(ct));
            }
        } else if matches!(body_kind, BodyKind::Json | BodyKind::Text) {
            let wants_form = hdrs
                .get(reqwest::header::CONTENT_TYPE)
                .and_then(|v| v.to_str().ok())
                .map(is_form_urlencoded_ct)
                .unwrap_or(false);
            if wants_form {
                if let Some(encoded) = encode_json_to_form_urlencoded(&body) {
                    body = encoded;
                }
            }
        }
    }
    (hdrs, body)
}

fn classify_reqwest_error(e: reqwest::Error) -> (i32, String) {
    if e.is_timeout() {
        (408, format!("请求超时: {e}"))
    } else if e.is_builder() {
        (400, format!("无效请求或URL: {e}"))
    } else if e.is_redirect() {
        (310, format!("重定向次数过多: {e}"))
    } else if e.is_connect() {
        (503, format!("网络连接失败: {e}"))
    } else if e.is_body() || e.is_decode() {
        (502, format!("读取响应体失败: {e}"))
    } else {
        (503, format!("HTTP请求失败: {e}"))
    }
}

#[allow(clippy::too_many_arguments)]
async fn execute_reqwest_classified(
    cli: Client,
    method: String,
    url: String,
    body: Vec<u8>,
    body_kind: BodyKind,
    content_type: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, Vec<u8>), (i32, String)> {
    let m = Method::from_bytes(method.trim().to_ascii_uppercase().as_bytes())
        .unwrap_or(Method::GET);
    let (hdrs, body) = prepare_headers_and_body(&defaults, &content_type, &extra_headers, body, body_kind);
    let mut req = cli.request(m, &url).headers(hdrs).timeout(timeout);
    if !body.is_empty() {
        req = req.body(body);
    }
    let resp = req.send().await.map_err(classify_reqwest_error)?;
    let meta = extract_meta(&resp);
    let bytes = resp.bytes().await.map_err(classify_reqwest_error)?.to_vec();
    Ok((meta, bytes))
}

#[allow(clippy::too_many_arguments)]
async fn execute_reqwest(
    cli: Client,
    method: String,
    url: String,
    body: Vec<u8>,
    body_kind: BodyKind,
    content_type: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, Vec<u8>), String> {
    execute_reqwest_classified(
        cli,
        method,
        url,
        body,
        body_kind,
        content_type,
        extra_headers,
        defaults,
        timeout,
    )
    .await
    .map_err(|(_code, msg)| msg)
}

#[allow(clippy::too_many_arguments)]
async fn execute_upload_file(
    cli: Client,
    url: String,
    field_name: String,
    file_path: String,
    extra_form_json: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, String), String> {
    let data = tokio::fs::read(&file_path)
        .await
        .map_err(|e| format!("读取上传文件失败: {e}"))?;
    let fname = Path::new(&file_path)
        .file_name()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_else(|| "file.bin".to_string());
    let mime = mime_guess::from_path(&file_path)
        .first_or_octet_stream()
        .essence_str()
        .to_string();

    let field = if field_name.is_empty() {
        "file".to_string()
    } else {
        field_name
    };
    let part = reqwest::multipart::Part::bytes(data)
        .file_name(fname)
        .mime_str(&mime)
        .map_err(|e| e.to_string())?;
    let mut form = reqwest::multipart::Form::new().part(field, part);

    if !extra_form_json.trim().is_empty() {
        if let Ok(serde_json::Value::Object(map)) = serde_json::from_str(&extra_form_json) {
            for (k, v) in map {
                let s = match v {
                    serde_json::Value::String(s) => s,
                    other => other.to_string(),
                };
                form = form.text(k, s);
            }
        }
    }

    let hdrs = build_header_map(&defaults, "", &extra_headers);
    let resp = cli
        .post(&url)
        .headers(hdrs)
        .multipart(form)
        .timeout(timeout)
        .send()
        .await
        .map_err(|e| e.to_string())?;
    let meta = extract_meta(&resp);
    let text = resp.text().await.map_err(|e| e.to_string())?;
    Ok((meta, text))
}

async fn execute_download_file(
    cli: Client,
    url: String,
    save_path: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<ResponseMeta, String> {
    let hdrs = build_header_map(&defaults, "", &extra_headers);
    let resp = cli
        .get(&url)
        .headers(hdrs)
        .timeout(timeout)
        .send()
        .await
        .map_err(|e| e.to_string())?;
    let meta = extract_meta(&resp);
    if !(200..300).contains(&meta.status) {
        return Ok(meta);
    }
    if let Some(parent) = Path::new(&save_path).parent() {
        if !parent.as_os_str().is_empty() {
            let _ = tokio::fs::create_dir_all(parent).await;
        }
    }
    let mut file = tokio::fs::File::create(&save_path)
        .await
        .map_err(|e| format!("创建目标文件失败: {e}"))?;
    let mut stream = resp.bytes_stream();
    while let Some(chunk) = stream.next().await {
        let data = chunk.map_err(|e| e.to_string())?;
        file.write_all(&data).await.map_err(|e| e.to_string())?;
    }
    file.flush().await.map_err(|e| e.to_string())?;
    Ok(meta)
}
