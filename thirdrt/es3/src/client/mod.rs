//! `对象存储客户端` 核心实现：S3 v4 兼容异步/同步客户端、分片上传、流式下载、
//! 元信息查询、ListObjectsV2 分页列举与本地预签名 URL 生成。

use core::ffi::{c_char, c_void};
use core::ptr;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use chrono::Utc;
use edk::abi::{JsonBox, JsonHandle, MDataInf, JSON_DATA_TYPE};
use reqwest::header::{AUTHORIZATION, CONTENT_TYPE};
use reqwest::{Client, Method, Response, StatusCode};
use serde_json::{json, Value};

use crate::sigv4::{
    sha256_hex, sign_request_headers, ParsedEndpoint, EMPTY_PAYLOAD_SHA256,
};
use crate::xml::parse_s3_error;

mod download_meta;
mod upload;

// ============================================================================
// 1. 单例 Tokio 运行时、Rustls 幂等初始化与 AsyncTask 完成桥接
// ============================================================================

#[inline]
pub fn tokio_rt() -> &'static tokio::runtime::Runtime {
    edk::tokio_rt::init_idempotent("es3-tokio", edk::tokio_rt::RuntimeProfile::ClientPool)
}

#[inline]
pub fn ensure_rustls_provider() {
    edk::tokio_rt::ensure_rustls_ring_provider();
}

#[inline]
pub fn block_on<F: core::future::Future>(fut: F) -> F::Output {
    let _ = tokio_rt();
    edk::tokio_rt::block_on(fut)
}

/// 完成返回 `SDT_BIN` 的 `@异步` 任务。
pub fn complete_async_bin(task: edk::host::AsyncTask, data: Vec<u8>) {
    let tid = task.id();
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        let p = if data.is_empty() {
            ptr::null()
        } else {
            data.as_ptr()
        };
        unsafe {
            (avt.complete_bin)(tid, p, data.len());
        }
    }
    let _ = task;
}

/// 完成返回原生 `JSON` (`JSON_DATA_TYPE`) 的 `@异步` 任务。
pub fn complete_async_json(task: edk::host::AsyncTask, val: Value) {
    let tid = task.id();
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        let json_text = serde_json::to_string(&val).unwrap_or_else(|_| "null".to_string());
        if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
            unsafe {
                let mut h: *mut JsonHandle = ptr::null_mut();
                let bytes = json_text.as_bytes();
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
            }
        } else {
            let bytes = json_text.as_bytes();
            unsafe {
                (avt.complete_text_utf8)(tid, bytes.as_ptr(), bytes.len());
            }
        }
    }
    let _ = task;
}

// ============================================================================
// 2. 错误类型与内部配置
// ============================================================================

#[derive(Clone, Debug)]
pub struct S3Error {
    pub code: i32,
    pub message: String,
}

impl S3Error {
    pub fn invalid(msg: impl Into<String>) -> Self {
        Self {
            code: 400,
            message: msg.into(),
        }
    }

    pub fn io(msg: impl Into<String>) -> Self {
        Self {
            code: -1,
            message: msg.into(),
        }
    }

    pub fn network(msg: impl Into<String>) -> Self {
        Self {
            code: -2,
            message: msg.into(),
        }
    }

    pub fn http(status: StatusCode, body: &str) -> Self {
        let code = status.as_u16() as i32;
        if let Some((err_code, err_msg)) = parse_s3_error(body) {
            let message = if err_msg.is_empty() {
                format!("S3 HTTP {code} ({err_code})")
            } else if err_code.is_empty() {
                format!("S3 HTTP {code}: {err_msg}")
            } else {
                format!("S3 HTTP {code} ({err_code}): {err_msg}")
            };
            return Self { code, message };
        }
        let snippet = body.trim();
        let message = if snippet.is_empty() {
            format!("S3 HTTP {code} {}", status.canonical_reason().unwrap_or(""))
                .trim()
                .to_string()
        } else {
            let short: String = snippet.chars().take(240).collect();
            format!("S3 HTTP {code}: {short}")
        };
        Self { code, message }
    }
}

pub(super) struct ConfiguredClient {
    pub(super) endpoint: ParsedEndpoint,
    pub(super) access_key: String,
    pub(super) secret_key: String,
    pub(super) bucket: String,
    pub(super) region: String,
    pub(super) path_style: bool,
    pub(super) http: Client,
}

impl ConfiguredClient {
    pub(super) fn resolve_bucket(&self, override_bucket: Option<&str>) -> Result<String, S3Error> {
        let candidate = override_bucket
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or(self.bucket.as_str())
            .trim();
        if candidate.is_empty() {
            return Err(S3Error::invalid("存储桶名不能为空"));
        }
        Ok(candidate.to_string())
    }

    pub(super) async fn send_signed(
        &self,
        method: Method,
        bucket: &str,
        key: Option<&str>,
        query: &[(&str, &str)],
        content_type: Option<&str>,
        body: Vec<u8>,
    ) -> Result<Response, S3Error> {
        let host = self.endpoint.host_header(Some(bucket), self.path_style);
        let canonical_uri = self
            .endpoint
            .canonical_uri(Some(bucket), key, self.path_style);
        let payload_hash = if body.is_empty() {
            EMPTY_PAYLOAD_SHA256.to_string()
        } else {
            sha256_hex(&body)
        };
        let signed = sign_request_headers(
            method.as_str(),
            &self.endpoint.scheme,
            &host,
            &canonical_uri,
            query,
            &[],
            &payload_hash,
            &self.access_key,
            &self.secret_key,
            &self.region,
            Utc::now(),
        );

        let mut req = self
            .http
            .request(method, &signed.url)
            .header("x-amz-date", &signed.amz_date)
            .header("x-amz-content-sha256", &signed.payload_hash)
            .header(AUTHORIZATION, &signed.authorization);

        if let Some(ct) = content_type.map(str::trim).filter(|s| !s.is_empty()) {
            req = req.header(CONTENT_TYPE, ct);
        }
        if !body.is_empty() {
            req = req.body(body);
        }

        req.send()
            .await
            .map_err(|e| S3Error::network(format!("S3 请求失败: {e}")))
    }
}

/// 根据文件扩展名推断常见 MIME 类型（未命中则回退 `application/octet-stream`）。
pub fn guess_content_type(path: &str) -> &'static str {
    let ext = Path::new(path)
        .extension()
        .and_then(|s| s.to_str())
        .map(|s| s.to_ascii_lowercase());
    match ext.as_deref() {
        Some("txt") | Some("log") | Some("md") => "text/plain; charset=utf-8",
        Some("html") | Some("htm") => "text/html; charset=utf-8",
        Some("css") => "text/css; charset=utf-8",
        Some("js") | Some("mjs") => "application/javascript; charset=utf-8",
        Some("json") => "application/json",
        Some("xml") => "application/xml",
        Some("csv") => "text/csv; charset=utf-8",
        Some("png") => "image/png",
        Some("jpg") | Some("jpeg") => "image/jpeg",
        Some("gif") => "image/gif",
        Some("webp") => "image/webp",
        Some("svg") => "image/svg+xml",
        Some("ico") => "image/x-icon",
        Some("pdf") => "application/pdf",
        Some("zip") => "application/zip",
        Some("gz") | Some("tgz") => "application/gzip",
        Some("tar") => "application/x-tar",
        Some("mp3") => "audio/mpeg",
        Some("wav") => "audio/wav",
        Some("mp4") => "video/mp4",
        Some("webm") => "video/webm",
        Some("wasm") => "application/wasm",
        _ => "application/octet-stream",
    }
}

pub(super) fn empty_meta_json() -> Value {
    json!({
        "exists": false,
        "size": 0u64,
        "etag": "",
        "content_type": "",
        "last_modified": ""
    })
}

pub(super) fn empty_list_json() -> Value {
    json!({
        "items": [],
        "is_truncated": false,
        "next_token": ""
    })
}

// ============================================================================
// 3. `S3ClientInner` 核心状态与配置管理
// ============================================================================

pub struct S3ClientInner {
    cfg: RwLock<Option<Arc<ConfiguredClient>>>,
    last_error: Mutex<String>,
    has_error: AtomicBool,
}

impl Default for S3ClientInner {
    fn default() -> Self {
        Self::new()
    }
}

impl S3ClientInner {
    pub fn new() -> Self {
        let _ = tokio_rt();
        ensure_rustls_provider();
        Self {
            cfg: RwLock::new(None),
            last_error: Mutex::new(String::new()),
            has_error: AtomicBool::new(false),
        }
    }

    pub(super) fn set_error(&self, msg: impl Into<String>) {
        let msg = msg.into();
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        let non_empty = !msg.is_empty();
        *g = msg;
        self.has_error.store(non_empty, Ordering::Release);
    }

    #[inline]
    pub(super) fn clear_error(&self) {
        if !self.has_error.load(Ordering::Acquire) {
            return;
        }
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        g.clear();
        self.has_error.store(false, Ordering::Release);
    }

    pub fn last_error(&self) -> String {
        if !self.has_error.load(Ordering::Acquire) {
            return String::new();
        }
        self.last_error
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    pub(super) fn get_cfg(&self) -> Result<Arc<ConfiguredClient>, S3Error> {
        let g = self.cfg.read().unwrap_or_else(|e| e.into_inner());
        g.as_ref()
            .map(Arc::clone)
            .ok_or_else(|| S3Error::invalid("对象存储客户端尚未调用 配置() 初始化"))
    }

    pub(super) fn record_result<T>(&self, res: Result<T, S3Error>) -> Result<T, S3Error> {
        match &res {
            Ok(_) => self.clear_error(),
            Err(e) => self.set_error(&e.message),
        }
        res
    }

    #[allow(clippy::too_many_arguments)]
    pub fn configure(
        &self,
        endpoint: &str,
        access_key: &str,
        secret_key: &str,
        bucket: &str,
        region: Option<&str>,
        path_style: Option<bool>,
        timeout_ms: Option<i32>,
    ) -> bool {
        let parsed = match ParsedEndpoint::parse(endpoint) {
            Ok(p) => p,
            Err(e) => {
                self.set_error(e);
                return false;
            }
        };
        let ak = access_key.trim();
        let sk = secret_key.trim();
        if ak.is_empty() || sk.is_empty() {
            self.set_error("AccessKey 与 SecretKey 均不能为空");
            return false;
        }
        let region_str = region
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or("us-east-1")
            .to_string();
        let use_path_style = path_style.unwrap_or(true);
        let timeout = match timeout_ms {
            Some(ms) if ms > 0 => (ms as u64).clamp(100, 3_600_000),
            _ => 30_000,
        };

        ensure_rustls_provider();
        let http = match Client::builder()
            .timeout(Duration::from_millis(timeout))
            .connect_timeout(Duration::from_millis(timeout.min(30_000)))
            .build()
        {
            Ok(c) => c,
            Err(e) => {
                self.set_error(format!("初始化 HTTP 客户端失败: {e}"));
                return false;
            }
        };

        let new_cfg = Arc::new(ConfiguredClient {
            endpoint: parsed,
            access_key: ak.to_string(),
            secret_key: sk.to_string(),
            bucket: bucket.trim().to_string(),
            region: region_str,
            path_style: use_path_style,
            http,
        });

        let mut w = self.cfg.write().unwrap_or_else(|e| e.into_inner());
        *w = Some(new_cfg);
        drop(w);
        self.clear_error();
        true
    }
}
