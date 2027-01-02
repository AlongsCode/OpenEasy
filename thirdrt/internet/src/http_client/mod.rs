//! 基于 reqwest/rustls 的 HTTP/1.1 + HTTP/2 客户端（HTTP客户端）。

mod async_ops;
mod response;
mod transport;

pub use response::{HttpClientResponseInner, HTTP_CLIENT_RESP_TYPE};

use std::collections::HashMap;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use reqwest::cookie::Jar;
use reqwest::redirect::Policy;
use reqwest::Client;

use crate::runtime::{ensure_rustls_provider, tokio_rt, BodyKind};

use response::ResponseMeta;
use transport::execute_reqwest;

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

    pub(self) fn get_or_build_client(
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

    pub(self) fn record_response(&self, meta: ResponseMeta) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.last_status = meta.status as i32;
        st.last_headers = meta.headers;
        st.last_url = meta.final_url;
        st.last_protocol = meta.protocol;
        st.last_error.clear();
    }

    pub(self) fn record_error(&self, err: String) {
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
}
