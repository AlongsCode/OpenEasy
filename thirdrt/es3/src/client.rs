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
use futures_util::StreamExt;
use reqwest::header::{AUTHORIZATION, CONTENT_LENGTH, CONTENT_TYPE, ETAG, LAST_MODIFIED};
use reqwest::{Client, Method, Response, StatusCode};
use serde_json::{json, Value};
use tokio::io::{AsyncReadExt, AsyncWriteExt};

use crate::sigv4::{
    presign_url, sha256_hex, sign_request_headers, ParsedEndpoint, EMPTY_PAYLOAD_SHA256,
};
use crate::xml::{
    build_complete_multipart_upload, build_create_bucket_configuration,
    parse_initiate_multipart_upload, parse_list_objects_v2, parse_s3_error, strip_etag_quotes,
};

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

struct ConfiguredClient {
    endpoint: ParsedEndpoint,
    access_key: String,
    secret_key: String,
    bucket: String,
    region: String,
    path_style: bool,
    http: Client,
}

impl ConfiguredClient {
    fn resolve_bucket(&self, override_bucket: Option<&str>) -> Result<String, S3Error> {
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

    async fn send_signed(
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

fn empty_meta_json() -> Value {
    json!({
        "exists": false,
        "size": 0u64,
        "etag": "",
        "content_type": "",
        "last_modified": ""
    })
}

fn empty_list_json() -> Value {
    json!({
        "items": [],
        "is_truncated": false,
        "next_token": ""
    })
}

async fn read_chunk(file: &mut tokio::fs::File, max_bytes: usize) -> Result<Vec<u8>, S3Error> {
    let mut buf = Vec::with_capacity(max_bytes.min(1024 * 1024));
    let mut tmp = vec![0u8; 64 * 1024];
    while buf.len() < max_bytes {
        let want = (max_bytes - buf.len()).min(tmp.len());
        let n = file
            .read(&mut tmp[..want])
            .await
            .map_err(|e| S3Error::io(format!("读取本地文件分片失败: {e}")))?;
        if n == 0 {
            break;
        }
        buf.extend_from_slice(&tmp[..n]);
    }
    Ok(buf)
}

// ============================================================================
// 3. `S3ClientInner` 核心实现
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

    fn set_error(&self, msg: impl Into<String>) {
        let msg = msg.into();
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        let non_empty = !msg.is_empty();
        *g = msg;
        self.has_error.store(non_empty, Ordering::Release);
    }

    #[inline]
    fn clear_error(&self) {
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

    fn get_cfg(&self) -> Result<Arc<ConfiguredClient>, S3Error> {
        let g = self.cfg.read().unwrap_or_else(|e| e.into_inner());
        g.as_ref()
            .map(Arc::clone)
            .ok_or_else(|| S3Error::invalid("对象存储客户端尚未调用 配置() 初始化"))
    }

    fn record_result<T>(&self, res: Result<T, S3Error>) -> Result<T, S3Error> {
        match &res {
            Ok(_) => self.clear_error(),
            Err(e) => self.set_error(&e.message),
        }
        res
    }

    // ------------------------------------------------------------------------
    // 配置
    // ------------------------------------------------------------------------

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

    // ------------------------------------------------------------------------
    // 创建桶
    // ------------------------------------------------------------------------

    async fn create_bucket_inner(&self, bucket: Option<&str>) -> Result<bool, S3Error> {
        let cfg = self.get_cfg()?;
        let target_bucket = cfg.resolve_bucket(bucket)?;
        let (body, ct) = if cfg.region.eq_ignore_ascii_case("us-east-1") {
            (Vec::new(), None)
        } else {
            (
                build_create_bucket_configuration(&cfg.region).into_bytes(),
                Some("application/xml"),
            )
        };
        let resp = cfg
            .send_signed(Method::PUT, &target_bucket, None, &[], ct, body)
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn create_bucket_sync(&self, bucket: Option<&str>) -> bool {
        let res = block_on(self.create_bucket_inner(bucket));
        self.record_result(res).unwrap_or(false)
    }

    pub fn create_bucket_async(self: Arc<Self>, bucket: Option<String>) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步创建桶",
            async move {
                let res = self.create_bucket_inner(bucket.as_deref()).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 上传字节集
    // ------------------------------------------------------------------------

    async fn put_bytes_inner(
        &self,
        key: &str,
        data: Vec<u8>,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or("application/octet-stream");

        let resp = cfg
            .send_signed(Method::PUT, &bucket, Some(key_trimmed), &[], Some(ct), data)
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn put_bytes_sync(&self, key: &str, data: &[u8], content_type: Option<&str>) -> bool {
        let res = block_on(self.put_bytes_inner(key, data.to_vec(), content_type));
        self.record_result(res).unwrap_or(false)
    }

    pub fn put_bytes_async(
        self: Arc<Self>,
        key: String,
        data: Vec<u8>,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步上传字节集",
            async move {
                let res = self
                    .put_bytes_inner(&key, data, content_type.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 上传文件
    // ------------------------------------------------------------------------

    async fn put_file_inner(
        &self,
        key: &str,
        local_path: &str,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let path_trimmed = local_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("本地文件路径不能为空"));
        }
        let data = tokio::fs::read(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("读取本地文件失败 ({path_trimmed}): {e}")))?;
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| guess_content_type(path_trimmed));
        self.put_bytes_inner(key, data, Some(ct)).await
    }

    pub fn put_file_sync(&self, key: &str, local_path: &str, content_type: Option<&str>) -> bool {
        let res = block_on(self.put_file_inner(key, local_path, content_type));
        self.record_result(res).unwrap_or(false)
    }

    pub fn put_file_async(
        self: Arc<Self>,
        key: String,
        local_path: String,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步上传文件",
            async move {
                let res = self
                    .put_file_inner(&key, &local_path, content_type.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 分片上传文件（Multipart Upload + 异常自动 Abort）
    // ------------------------------------------------------------------------

    pub async fn multipart_upload_file_with_part_bytes(
        &self,
        key: &str,
        local_path: &str,
        part_size_bytes: usize,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let path_trimmed = local_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("本地文件路径不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let part_bytes = part_size_bytes.max(1024);
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| guess_content_type(path_trimmed));

        let mut file = tokio::fs::File::open(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("打开本地文件失败 ({path_trimmed}): {e}")))?;

        // 1. Initiate Multipart Upload: POST /{key}?uploads
        let init_resp = cfg
            .send_signed(
                Method::POST,
                &bucket,
                Some(key_trimmed),
                &[("uploads", "")],
                Some(ct),
                Vec::new(),
            )
            .await?;
        let init_status = init_resp.status();
        let init_body = init_resp.text().await.unwrap_or_default();
        if !init_status.is_success() {
            return Err(S3Error::http(init_status, &init_body));
        }
        let upload_id =
            parse_initiate_multipart_upload(&init_body).map_err(S3Error::io)?;

        // 2. Upload Parts + 3. Complete Multipart Upload (any error triggers Abort)
        let upload_res: Result<(), S3Error> = async {
            let mut parts: Vec<(u32, String)> = Vec::new();
            let mut part_number: u32 = 1;

            loop {
                let chunk = read_chunk(&mut file, part_bytes).await?;
                if chunk.is_empty() && part_number > 1 {
                    break;
                }
                let is_empty_file = chunk.is_empty() && part_number == 1;
                let pn_str = part_number.to_string();
                let resp = cfg
                    .send_signed(
                        Method::PUT,
                        &bucket,
                        Some(key_trimmed),
                        &[("partNumber", pn_str.as_str()), ("uploadId", upload_id.as_str())],
                        None,
                        chunk,
                    )
                    .await?;
                let status = resp.status();
                if !status.is_success() {
                    let body = resp.text().await.unwrap_or_default();
                    return Err(S3Error::http(status, &body));
                }
                let etag = resp
                    .headers()
                    .get(ETAG)
                    .and_then(|v| v.to_str().ok())
                    .map(|s| s.trim().to_string())
                    .filter(|s| !s.is_empty())
                    .ok_or_else(|| {
                        S3Error::io(format!("分片 {part_number} 上传响应缺少 ETag 头"))
                    })?;
                parts.push((part_number, etag));
                if is_empty_file {
                    break;
                }
                part_number = part_number
                    .checked_add(1)
                    .ok_or_else(|| S3Error::invalid("分片数量超出上限"))?;
            }

            let complete_xml = build_complete_multipart_upload(&parts);
            let comp_resp = cfg
                .send_signed(
                    Method::POST,
                    &bucket,
                    Some(key_trimmed),
                    &[("uploadId", upload_id.as_str())],
                    Some("application/xml"),
                    complete_xml.into_bytes(),
                )
                .await?;
            let comp_status = comp_resp.status();
            let comp_body = comp_resp.text().await.unwrap_or_default();
            if !comp_status.is_success() {
                return Err(S3Error::http(comp_status, &comp_body));
            }
            // S3 协议特性：CompleteMultipartUpload 有可能在 HTTP 200 中返回 <Error> XML
            if parse_s3_error(&comp_body).is_some()
                && !comp_body.contains("CompleteMultipartUploadResult")
            {
                return Err(S3Error::http(StatusCode::INTERNAL_SERVER_ERROR, &comp_body));
            }
            Ok(())
        }
        .await;

        match upload_res {
            Ok(()) => Ok(true),
            Err(err) => {
                // 自动发送 AbortMultipartUpload 清理已上传分片
                let _ = cfg
                    .send_signed(
                        Method::DELETE,
                        &bucket,
                        Some(key_trimmed),
                        &[("uploadId", upload_id.as_str())],
                        None,
                        Vec::new(),
                    )
                    .await;
                Err(err)
            }
        }
    }

    fn resolve_part_bytes(part_size_mb: Option<i32>) -> usize {
        let mb = match part_size_mb {
            Some(v) if v > 0 => v.clamp(1, 512) as usize,
            _ => 5,
        };
        mb * 1024 * 1024
    }

    pub fn multipart_upload_file_sync(
        &self,
        key: &str,
        local_path: &str,
        part_size_mb: Option<i32>,
        content_type: Option<&str>,
    ) -> bool {
        let part_bytes = Self::resolve_part_bytes(part_size_mb);
        let res = block_on(self.multipart_upload_file_with_part_bytes(
            key,
            local_path,
            part_bytes,
            content_type,
        ));
        self.record_result(res).unwrap_or(false)
    }

    pub fn multipart_upload_file_async(
        self: Arc<Self>,
        key: String,
        local_path: String,
        part_size_mb: Option<i32>,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        let part_bytes = Self::resolve_part_bytes(part_size_mb);
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步分片上传文件",
            async move {
                let res = self
                    .multipart_upload_file_with_part_bytes(
                        &key,
                        &local_path,
                        part_bytes,
                        content_type.as_deref(),
                    )
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 下载字节集
    // ------------------------------------------------------------------------

    async fn get_bytes_inner(&self, key: &str) -> Result<Vec<u8>, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(Method::GET, &bucket, Some(key_trimmed), &[], None, Vec::new())
            .await?;
        let status = resp.status();
        if status.is_success() {
            resp.bytes()
                .await
                .map(|b| b.to_vec())
                .map_err(|e| S3Error::network(format!("读取对象数据失败: {e}")))
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn get_bytes_sync(&self, key: &str) -> Vec<u8> {
        let res = block_on(self.get_bytes_inner(key));
        self.record_result(res).unwrap_or_default()
    }

    pub fn get_bytes_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步下载字节集",
            async move {
                let res = self.get_bytes_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_bin,
        )
    }

    // ------------------------------------------------------------------------
    // 下载文件（流式落盘）
    // ------------------------------------------------------------------------

    async fn get_file_inner(&self, key: &str, save_path: &str) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let path_trimmed = save_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("保存路径不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(Method::GET, &bucket, Some(key_trimmed), &[], None, Vec::new())
            .await?;
        let status = resp.status();
        if !status.is_success() {
            let text = resp.text().await.unwrap_or_default();
            return Err(S3Error::http(status, &text));
        }

        if let Some(parent) = Path::new(path_trimmed).parent() {
            if !parent.as_os_str().is_empty() {
                tokio::fs::create_dir_all(parent).await.map_err(|e| {
                    S3Error::io(format!("创建保存目录失败 ({}): {e}", parent.display()))
                })?;
            }
        }
        let mut file = tokio::fs::File::create(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("创建本地文件失败 ({path_trimmed}): {e}")))?;
        let mut stream = resp.bytes_stream();
        while let Some(chunk) = stream.next().await {
            let bytes =
                chunk.map_err(|e| S3Error::network(format!("流式读取对象内容失败: {e}")))?;
            file.write_all(&bytes)
                .await
                .map_err(|e| S3Error::io(format!("写入本地文件失败 ({path_trimmed}): {e}")))?;
        }
        file.flush()
            .await
            .map_err(|e| S3Error::io(format!("刷新本地文件失败 ({path_trimmed}): {e}")))?;
        Ok(true)
    }

    pub fn get_file_sync(&self, key: &str, save_path: &str) -> bool {
        let res = block_on(self.get_file_inner(key, save_path));
        self.record_result(res).unwrap_or(false)
    }

    pub fn get_file_async(self: Arc<Self>, key: String, save_path: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步下载文件",
            async move {
                let res = self.get_file_inner(&key, &save_path).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 删除对象
    // ------------------------------------------------------------------------

    async fn delete_object_inner(&self, key: &str) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(
                Method::DELETE,
                &bucket,
                Some(key_trimmed),
                &[],
                None,
                Vec::new(),
            )
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn delete_object_sync(&self, key: &str) -> bool {
        let res = block_on(self.delete_object_inner(key));
        self.record_result(res).unwrap_or(false)
    }

    pub fn delete_object_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步删除对象",
            async move {
                let res = self.delete_object_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 对象是否存在 & 取对象元信息（HEAD）
    // ------------------------------------------------------------------------

    async fn head_object_inner(&self, key: &str) -> Result<Value, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(Method::HEAD, &bucket, Some(key_trimmed), &[], None, Vec::new())
            .await?;
        let status = resp.status();
        if status == StatusCode::NOT_FOUND {
            return Ok(empty_meta_json());
        }
        if !status.is_success() {
            let text = resp.text().await.unwrap_or_default();
            return Err(S3Error::http(status, &text));
        }

        let headers = resp.headers();
        let size = headers
            .get(CONTENT_LENGTH)
            .and_then(|v| v.to_str().ok())
            .and_then(|s| s.trim().parse::<u64>().ok())
            .unwrap_or(0);
        let etag = headers
            .get(ETAG)
            .and_then(|v| v.to_str().ok())
            .map(strip_etag_quotes)
            .unwrap_or_default();
        let content_type = headers
            .get(CONTENT_TYPE)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.trim().to_string())
            .unwrap_or_default();
        let last_modified = headers
            .get(LAST_MODIFIED)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.trim().to_string())
            .unwrap_or_default();

        Ok(json!({
            "exists": true,
            "size": size,
            "etag": etag,
            "content_type": content_type,
            "last_modified": last_modified
        }))
    }

    pub fn object_exists_sync(&self, key: &str) -> bool {
        let res = block_on(self.head_object_inner(key))
            .map(|v| v.get("exists").and_then(Value::as_bool).unwrap_or(false));
        self.record_result(res).unwrap_or(false)
    }

    pub fn object_exists_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步对象是否存在",
            async move {
                let res = self.head_object_inner(&key).await.map(|v| {
                    v.get("exists").and_then(Value::as_bool).unwrap_or(false)
                });
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, exists| task.complete_bool(exists),
        )
    }

    pub fn head_object_sync(&self, key: &str) -> Value {
        let res = block_on(self.head_object_inner(key));
        self.record_result(res).unwrap_or_else(|_| empty_meta_json())
    }

    pub fn head_object_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步取对象元信息",
            async move {
                let res = self.head_object_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_json,
        )
    }

    // ------------------------------------------------------------------------
    // 列举对象（ListObjectsV2）
    // ------------------------------------------------------------------------

    async fn list_objects_inner(
        &self,
        prefix: Option<&str>,
        max_keys: Option<i32>,
        next_token: Option<&str>,
    ) -> Result<Value, S3Error> {
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;

        let max_keys_str;
        let mut query: Vec<(&str, &str)> = vec![("list-type", "2")];
        if let Some(p) = prefix.filter(|s| !s.is_empty()) {
            query.push(("prefix", p));
        }
        if let Some(mk) = max_keys.filter(|&n| n > 0) {
            max_keys_str = mk.clamp(1, 1000).to_string();
            query.push(("max-keys", max_keys_str.as_str()));
        }
        if let Some(tok) = next_token.filter(|s| !s.is_empty()) {
            query.push(("continuation-token", tok));
        }

        let resp = cfg
            .send_signed(Method::GET, &bucket, None, &query, None, Vec::new())
            .await?;
        let status = resp.status();
        let body = resp.text().await.unwrap_or_default();
        if !status.is_success() {
            return Err(S3Error::http(status, &body));
        }

        let parsed = parse_list_objects_v2(&body);
        let items: Vec<Value> = parsed
            .items
            .into_iter()
            .map(|it| {
                json!({
                    "key": it.key,
                    "size": it.size,
                    "etag": it.etag,
                    "last_modified": it.last_modified
                })
            })
            .collect();
        Ok(json!({
            "items": items,
            "is_truncated": parsed.is_truncated,
            "next_token": parsed.next_token
        }))
    }

    pub fn list_objects_sync(
        &self,
        prefix: Option<&str>,
        max_keys: Option<i32>,
        next_token: Option<&str>,
    ) -> Value {
        let res = block_on(self.list_objects_inner(prefix, max_keys, next_token));
        self.record_result(res).unwrap_or_else(|_| empty_list_json())
    }

    pub fn list_objects_async(
        self: Arc<Self>,
        prefix: Option<String>,
        max_keys: Option<i32>,
        next_token: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步列举对象",
            async move {
                let res = self
                    .list_objects_inner(prefix.as_deref(), max_keys, next_token.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_json,
        )
    }

    // ------------------------------------------------------------------------
    // 预签名 URL（纯本地 SigV4 计算，零网络 I/O）
    // ------------------------------------------------------------------------

    fn presign_inner(
        &self,
        method: &str,
        key: &str,
        expires_secs: Option<i32>,
        content_type: Option<&str>,
    ) -> Result<String, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let expires = match expires_secs {
            Some(s) if s > 0 => (s as u32).clamp(1, 604_800),
            _ => 3600,
        };
        let host = cfg.endpoint.host_header(Some(&bucket), cfg.path_style);
        let canonical_uri = cfg
            .endpoint
            .canonical_uri(Some(&bucket), Some(key_trimmed), cfg.path_style);

        let mut extra_headers: Vec<(&str, &str)> = Vec::new();
        if let Some(ct) = content_type.map(str::trim).filter(|s| !s.is_empty()) {
            extra_headers.push(("content-type", ct));
        }

        let signed = presign_url(
            method,
            &cfg.endpoint.scheme,
            &host,
            &canonical_uri,
            &[],
            &extra_headers,
            expires,
            &cfg.access_key,
            &cfg.secret_key,
            &cfg.region,
            Utc::now(),
        );
        Ok(signed.url)
    }

    pub fn presign_get_url(&self, key: &str, expires_secs: Option<i32>) -> String {
        let res = self.presign_inner("GET", key, expires_secs, None);
        self.record_result(res).unwrap_or_default()
    }

    pub fn presign_put_url(
        &self,
        key: &str,
        expires_secs: Option<i32>,
        content_type: Option<&str>,
    ) -> String {
        let res = self.presign_inner("PUT", key, expires_secs, content_type);
        self.record_result(res).unwrap_or_default()
    }
}
