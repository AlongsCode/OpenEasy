//! 基于 reqwest/rustls 的 HTTP/1.1 + HTTP/2 客户端（HTTP客户端）。

use core::ffi::{c_char, c_void};
use core::ptr;
use std::collections::HashMap;
use std::path::Path;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use edk::abi::{AsyncVTable, JsonBox, JsonHandle, MDataInf, JSON_DATA_TYPE};
use futures_util::StreamExt;
use reqwest::cookie::Jar;
use reqwest::header::{HeaderMap, HeaderName, HeaderValue};
use reqwest::redirect::Policy;
use reqwest::{Client, Method, Version};
use tokio::io::AsyncWriteExt;

use crate::runtime::{ensure_rustls_provider, tokio_rt};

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
        let bytes = self.request_bin_sync(method, url, body.as_bytes().to_vec(), content_type, extra_headers);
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
        let _ = self.request_bin_sync("HEAD", url, Vec::new(), "", extra_headers);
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
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body.as_bytes().to_vec(),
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
        self.spawn_async_request(
            method.to_string(),
            url.to_string(),
            body,
            content_type.to_string(),
            extra_headers.to_string(),
            true,
        )
    }

    /// 并发安全的异步 HTTP/HTTPS 详情请求：不改写共享 `last_*` 状态，直接向当前协程返回独立原生 JSON 对象
    /// `{"ok":bool,"status":i32,"body":text,"headers":{...},"url":text,"protocol":text,"error":text}`。
    pub fn request_detail_async(
        self: &Arc<Self>,
        method: &str,
        url: &str,
        body: &str,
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
        let body = body.as_bytes().to_vec();
        let content_type = content_type.to_string();
        let extra_headers = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let result = match client_inner.get_or_build_client() {
                Ok((cli, defaults, timeout)) => {
                    execute_reqwest(
                        cli,
                        method,
                        url_orig.clone(),
                        body,
                        content_type,
                        extra_headers,
                        defaults,
                        timeout,
                    )
                    .await
                }
                Err(e) => Err(e),
            };
            let detail = match result {
                Ok((meta, bytes)) => {
                    let ok = (200..300).contains(&meta.status);
                    let mut hdr_obj = serde_json::Map::with_capacity(meta.headers.len());
                    for (k, v) in meta.headers {
                        hdr_obj.insert(k, serde_json::Value::String(v));
                    }
                    let body_str = String::from_utf8_lossy(&bytes).into_owned();
                    serde_json::json!({
                        "ok": ok,
                        "status": meta.status as i32,
                        "body": body_str,
                        "headers": serde_json::Value::Object(hdr_obj),
                        "url": meta.final_url,
                        "protocol": meta.protocol,
                        "error": "",
                    })
                }
                Err(e) => serde_json::json!({
                    "ok": false,
                    "status": 0,
                    "body": "",
                    "headers": {},
                    "url": url_orig,
                    "protocol": "",
                    "error": e,
                }),
            };
            let json_text = detail.to_string();
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    complete_task_json_bytes(avt2, task_id, json_text.as_bytes());
                }
            }
        });
        task_id
    }

    fn spawn_async_request(
        self: &Arc<Self>,
        method: String,
        url: String,
        body: Vec<u8>,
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
                    execute_reqwest(cli, method, url, body, content_type, extra_headers, defaults, timeout).await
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

unsafe fn complete_task_json_bytes(avt: &AsyncVTable, tid: i64, bytes: &[u8]) {
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        let mut h: *mut JsonHandle = ptr::null_mut();
        let _ = (jvt.parse)(
            &mut h as *mut *mut JsonHandle,
            bytes.as_ptr() as *const c_char,
            bytes.len(),
            None,
            ptr::null_mut(),
        );
        if h.is_null() {
            h = (jvt.create_null)();
        }
        let jb = JsonBox { handle: h };
        let mut out = MDataInf::zeroed();
        out.dt_data_type = JSON_DATA_TYPE;
        out.value.compound_data = &jb as *const JsonBox as *mut c_void;
        (avt.complete_mdata)(tid, &out);
        if !h.is_null() {
            (jvt.release)(h);
        }
    } else {
        (avt.complete_text_utf8)(tid, bytes.as_ptr(), bytes.len());
    }
}

fn build_header_map(
    defaults: &HashMap<String, String>,
    content_type: &str,
    extra_headers: &str,
) -> HeaderMap {
    if defaults.is_empty() && content_type.is_empty() && extra_headers.is_empty() {
        return HeaderMap::new();
    }
    let mut map = HeaderMap::with_capacity(defaults.len() + 2);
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
    for line in extra_headers.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        if let Some((k, v)) = trimmed.split_once(':') {
            if let (Ok(hn), Ok(hv)) = (
                HeaderName::from_bytes(k.trim().as_bytes()),
                HeaderValue::from_str(v.trim()),
            ) {
                map.insert(hn, hv);
            }
        }
    }
    map
}

#[allow(clippy::too_many_arguments)]
async fn execute_reqwest(
    cli: Client,
    method: String,
    url: String,
    body: Vec<u8>,
    content_type: String,
    extra_headers: String,
    defaults: Arc<HashMap<String, String>>,
    timeout: Duration,
) -> Result<(ResponseMeta, Vec<u8>), String> {
    let m = Method::from_bytes(method.trim().to_ascii_uppercase().as_bytes())
        .unwrap_or(Method::GET);
    let hdrs = build_header_map(&defaults, &content_type, &extra_headers);
    let mut req = cli.request(m, &url).headers(hdrs).timeout(timeout);
    if !body.is_empty() {
        req = req.body(body);
    }
    let resp = req.send().await.map_err(|e| e.to_string())?;
    let meta = extract_meta(&resp);
    let bytes = resp.bytes().await.map_err(|e| e.to_string())?.to_vec();
    Ok((meta, bytes))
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
