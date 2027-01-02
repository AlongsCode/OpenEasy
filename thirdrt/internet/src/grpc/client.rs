//! 原生 HTTP/2 gRPC 客户端（`GrpcClientInner`），支持明文 h2c、TLS ALPN `h2`、长连接复用、
//! 字节集/结构同步调用以及 `@异步` 协程任务桥接。

use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Duration;

use bytes::Bytes;
use edk::abi::MDataInf;
use edk::reflect::StructArgRef;
use http::header::{HeaderName, HeaderValue};
use http::{Method, Request, StatusCode, Uri, Version};
use http_body_util::{BodyExt, Full};
use hyper::client::conn::http2 as h2_client;
use hyper_util::rt::{TokioExecutor, TokioIo};
use rustls::pki_types::ServerName;
use tokio::net::TcpStream;
use tokio::sync::Mutex as AsyncMutex;
use tokio::time::timeout;
use tokio_rustls::TlsConnector;

use crate::runtime::{complete_async_error, ensure_rustls_provider, tokio_rt};

use super::pb_decode::decode_pb_struct_arg;
use super::pb_encode::encode_pb_struct_arg;
use super::registry::normalize_grpc_path;
use super::transport::build_h2_tls_client_config;
use super::wire::{
    block_on_rt, decode_grpc_frame_with_encoding, encode_grpc_frame, grpc_percent_decode,
    metadata_map_to_json, GRPC_DEADLINE_EXCEEDED, GRPC_FAILED_PRECONDITION, GRPC_INTERNAL,
    GRPC_INVALID_ARGUMENT, GRPC_OK, GRPC_PERMISSION_DENIED, GRPC_UNAUTHENTICATED, GRPC_UNAVAILABLE,
    GRPC_UNIMPLEMENTED, GRPC_UNKNOWN,
};

#[derive(Clone, Debug)]
struct GrpcEndpoint {
    is_tls: bool,
    host: String,
    port: u16,
    authority: String,
    scheme: String,
}

fn parse_grpc_endpoint(raw: &str) -> Result<GrpcEndpoint, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("gRPC 服务器地址不能为空".to_string());
    }
    let with_scheme = if trimmed.contains("://") {
        trimmed.to_string()
    } else {
        format!("http://{trimmed}")
    };
    let uri: Uri = with_scheme
        .parse()
        .map_err(|e| format!("无效的 gRPC 目标 URL「{trimmed}」: {e}"))?;
    let scheme = uri
        .scheme_str()
        .unwrap_or("http")
        .to_ascii_lowercase();
    let is_tls = match scheme.as_str() {
        "https" => true,
        "http" => false,
        other => return Err(format!("不支持的 gRPC 协议前缀: {other}（仅支持 http / https）")),
    };
    let host = uri
        .host()
        .ok_or_else(|| format!("gRPC 目标 URL 缺少主机名: {trimmed}"))?
        .to_string();
    let port = uri.port_u16().unwrap_or(if is_tls { 443 } else { 80 });
    let clean_host = host.trim_matches(&['[', ']'][..]).to_string();
    let authority = if host.starts_with('[') || !clean_host.contains(':') {
        format!("{host}:{port}")
    } else {
        format!("[{clean_host}]:{port}")
    };
    Ok(GrpcEndpoint {
        is_tls,
        host: clean_host,
        port,
        authority,
        scheme,
    })
}

struct H2ClientConn {
    endpoint: GrpcEndpoint,
    sender: h2_client::SendRequest<Full<Bytes>>,
}

struct GrpcClientMeta {
    endpoint: Option<GrpcEndpoint>,
    default_headers: HashMap<String, String>,
    last_status: i32,
    last_message: String,
    last_response_metadata_json: String,
    last_error: String,
}

impl Default for GrpcClientMeta {
    fn default() -> Self {
        Self {
            endpoint: None,
            default_headers: HashMap::new(),
            last_status: 0,
            last_message: String::new(),
            last_response_metadata_json: "{}".to_string(),
            last_error: String::new(),
        }
    }
}

pub struct GrpcClientInner {
    conn: AsyncMutex<Option<H2ClientConn>>,
    meta: Mutex<GrpcClientMeta>,
    timeout_ms: AtomicI32,
    insecure_tls: AtomicBool,
}

impl GrpcClientInner {
    pub fn new() -> Self {
        ensure_rustls_provider();
        Self {
            conn: AsyncMutex::new(None),
            meta: Mutex::new(GrpcClientMeta::default()),
            timeout_ms: AtomicI32::new(15_000),
            insecure_tls: AtomicBool::new(false),
        }
    }

    pub fn set_timeout(&self, ms: i32) {
        self.timeout_ms
            .store(ms.clamp(100, 600_000), Ordering::Release);
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
        let prev = self.insecure_tls.swap(insecure, Ordering::AcqRel);
        if prev != insecure {
            // 下次调用按新的 TLS 验证策略重建连接
            let _ = block_on_rt(async {
                *self.conn.lock().await = None;
            });
        }
    }

    pub fn set_header(&self, key: &str, val: &str) {
        let k = key.trim().to_ascii_lowercase();
        if k.is_empty() || k.starts_with(':') {
            return;
        }
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .insert(k, val.to_string());
    }

    pub fn clear_headers(&self) {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .clear();
    }

    pub fn last_status(&self) -> i32 {
        self.meta.lock().unwrap_or_else(|e| e.into_inner()).last_status
    }

    pub fn last_message(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_message
            .clone()
    }

    pub fn response_metadata_json(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_response_metadata_json
            .clone()
    }

    pub fn last_error(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_error
            .clone()
    }

    fn record_result(
        &self,
        status: i32,
        message: String,
        meta_json: String,
        error: String,
    ) {
        let mut g = self.meta.lock().unwrap_or_else(|e| e.into_inner());
        g.last_status = status;
        g.last_message = message;
        g.last_response_metadata_json = meta_json;
        g.last_error = error;
    }

    pub fn close(&self) {
        let _ = block_on_rt(async {
            *self.conn.lock().await = None;
        });
    }

    async fn handshake_endpoint(
        ep: &GrpcEndpoint,
        insecure_tls: bool,
        dur: Duration,
    ) -> Result<h2_client::SendRequest<Full<Bytes>>, (i32, String)> {
        let addr = format!("{}:{}", ep.host, ep.port);
        let tcp = timeout(dur, TcpStream::connect(&addr))
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, format!("连接 gRPC 服务超时: {addr}")))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("连接 gRPC 服务 {addr} 失败: {e}")))?;
        let _ = tcp.set_nodelay(true);

        if ep.is_tls {
            let sni = ServerName::try_from(ep.host.clone()).map_err(|_| {
                (
                    GRPC_INVALID_ARGUMENT,
                    format!("无效的 TLS 服务器主机名: {}", ep.host),
                )
            })?;
            let connector = TlsConnector::from(build_h2_tls_client_config(insecure_tls));
            let tls_stream = timeout(dur, connector.connect(sni, tcp))
                .await
                .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC TLS 握手超时".to_string()))?
                .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC TLS 握手失败: {e}")))?;
            let io = TokioIo::new(tls_stream);
            let (sender, conn) = timeout(
                dur,
                h2_client::Builder::new(TokioExecutor::new()).handshake(io),
            )
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC HTTP/2 握手超时".to_string()))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC HTTP/2 握手失败: {e}")))?;
            tokio::spawn(async move {
                let _ = conn.await;
            });
            Ok(sender)
        } else {
            let io = TokioIo::new(tcp);
            let (sender, conn) = timeout(
                dur,
                h2_client::Builder::new(TokioExecutor::new()).handshake(io),
            )
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC h2c 握手超时".to_string()))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC h2c 握手失败: {e}")))?;
            tokio::spawn(async move {
                let _ = conn.await;
            });
            Ok(sender)
        }
    }

    pub fn connect_sync(&self, url: &str, timeout_override_ms: Option<i32>) -> bool {
        if let Some(ms) = timeout_override_ms {
            if ms > 0 {
                self.set_timeout(ms);
            }
        }
        let ep = match parse_grpc_endpoint(url) {
            Ok(e) => e,
            Err(e) => {
                self.record_result(GRPC_INVALID_ARGUMENT, e.clone(), "{}".to_string(), e);
                return false;
            }
        };
        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire) as u64);
        let insecure = self.insecure_tls.load(Ordering::Acquire);
        match block_on_rt(Self::handshake_endpoint(&ep, insecure, dur)) {
            Ok(sender) => {
                {
                    let mut m = self.meta.lock().unwrap_or_else(|e| e.into_inner());
                    m.endpoint = Some(ep.clone());
                    m.last_status = GRPC_OK;
                    m.last_message.clear();
                    m.last_error.clear();
                }
                let _ = block_on_rt(async {
                    *self.conn.lock().await = Some(H2ClientConn {
                        endpoint: ep,
                        sender,
                    });
                });
                true
            }
            Err((code, msg)) => {
                self.record_result(code, msg.clone(), "{}".to_string(), msg);
                false
            }
        }
    }

    async fn get_or_connect_sender(
        &self,
        dur: Duration,
    ) -> Result<(GrpcEndpoint, h2_client::SendRequest<Full<Bytes>>), (i32, String)> {
        let mut guard = self.conn.lock().await;
        if let Some(existing) = guard.as_ref() {
            if !existing.sender.is_closed() {
                return Ok((existing.endpoint.clone(), existing.sender.clone()));
            }
        }
        let ep = self
            .meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .endpoint
            .clone()
            .ok_or_else(|| (GRPC_FAILED_PRECONDITION, "gRPC客户端尚未连接，请先调用 连接()".to_string()))?;
        let insecure = self.insecure_tls.load(Ordering::Acquire);
        let sender = Self::handshake_endpoint(&ep, insecure, dur).await?;
        let cloned = sender.clone();
        *guard = Some(H2ClientConn {
            endpoint: ep.clone(),
            sender,
        });
        Ok((ep, cloned))
    }

    pub async fn call_bytes_impl(
        &self,
        path: &str,
        req_bytes: &[u8],
        metadata_json: &str,
    ) -> Result<Vec<u8>, (i32, String)> {
        let norm_path = normalize_grpc_path(path);
        let frame = encode_grpc_frame(req_bytes, false).map_err(|e| {
            self.record_result(GRPC_INVALID_ARGUMENT, e.clone(), "{}".to_string(), e.clone());
            (GRPC_INVALID_ARGUMENT, e)
        })?;

        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire) as u64);
        let (ep, mut sender) = match self.get_or_connect_sender(dur).await {
            Ok(v) => v,
            Err((code, msg)) => {
                self.record_result(code, msg.clone(), "{}".to_string(), msg.clone());
                return Err((code, msg));
            }
        };

        let uri_str = format!("{}://{}{}", ep.scheme, ep.authority, norm_path);
        let uri: Uri = uri_str.parse().map_err(|e| {
            let msg = format!("构造 gRPC 请求 URI 失败「{uri_str}」: {e}");
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg.clone());
            (GRPC_INVALID_ARGUMENT, msg)
        })?;

        let mut req_builder = Request::builder()
            .method(Method::POST)
            .uri(uri)
            .version(Version::HTTP_2)
            .header("content-type", "application/grpc")
            .header("te", "trailers")
            .header("grpc-accept-encoding", "identity, gzip")
            .header("user-agent", "openeasy-grpc/3.1")
            .header("grpc-timeout", format!("{}m", dur.as_millis().max(1)));

        let default_hdrs = self
            .meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .clone();
        for (k, v) in &default_hdrs {
            if let (Ok(hn), Ok(hv)) = (
                HeaderName::from_bytes(k.as_bytes()),
                HeaderValue::from_str(v),
            ) {
                req_builder = req_builder.header(hn, hv);
            }
        }

        let meta_t = metadata_json.trim();
        if !meta_t.is_empty() {
            let parsed: serde_json::Value = serde_json::from_str(meta_t).map_err(|e| {
                let msg = format!("解析调用元数据 JSON 失败: {e}");
                self.record_result(
                    GRPC_INVALID_ARGUMENT,
                    msg.clone(),
                    "{}".to_string(),
                    msg.clone(),
                );
                (GRPC_INVALID_ARGUMENT, msg)
            })?;
            if let Some(obj) = parsed.as_object() {
                for (k, v) in obj {
                    let key_low = k.trim().to_ascii_lowercase();
                    if key_low.is_empty() || key_low.starts_with(':') {
                        continue;
                    }
                    let val_s = match v {
                        serde_json::Value::String(s) => s.clone(),
                        other => other.to_string(),
                    };
                    if let (Ok(hn), Ok(hv)) = (
                        HeaderName::from_bytes(key_low.as_bytes()),
                        HeaderValue::from_str(&val_s),
                    ) {
                        req_builder = req_builder.header(hn, hv);
                    }
                }
            }
        }

        let request = req_builder
            .body(Full::new(Bytes::from(frame)))
            .map_err(|e| {
                let msg = format!("构造 gRPC HTTP/2 请求失败: {e}");
                self.record_result(GRPC_INTERNAL, msg.clone(), "{}".to_string(), msg.clone());
                (GRPC_INTERNAL, msg)
            })?;

        let response = timeout(dur, async {
            sender
                .ready()
                .await
                .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC 连接未就绪: {e}")))?;
            sender
                .send_request(request)
                .await
                .map_err(|e| (GRPC_UNAVAILABLE, format!("发送 gRPC HTTP/2 请求失败: {e}")))
        })
        .await
        .map_err(|_| {
            let msg = format!("gRPC 调用超时 ({} ms)", dur.as_millis());
            self.record_result(
                GRPC_DEADLINE_EXCEEDED,
                msg.clone(),
                "{}".to_string(),
                msg.clone(),
            );
            (GRPC_DEADLINE_EXCEEDED, msg)
        })?
        .map_err(|(code, msg)| {
            self.record_result(code, msg.clone(), "{}".to_string(), msg.clone());
            (code, msg)
        })?;

        let http_status = response.status();
        let initial_headers = response.headers().clone();
        let resp_encoding = initial_headers
            .get("grpc-encoding")
            .and_then(|v| v.to_str().ok())
            .unwrap_or("identity")
            .to_string();

        let collected = timeout(dur, response.into_body().collect())
            .await
            .map_err(|_| {
                let msg = format!("gRPC 读取响应超时 ({} ms)", dur.as_millis());
                self.record_result(
                    GRPC_DEADLINE_EXCEEDED,
                    msg.clone(),
                    "{}".to_string(),
                    msg.clone(),
                );
                (GRPC_DEADLINE_EXCEEDED, msg)
            })?
            .map_err(|e| {
                let msg = format!("gRPC 读取响应流失败: {e}");
                self.record_result(GRPC_INTERNAL, msg.clone(), "{}".to_string(), msg.clone());
                (GRPC_INTERNAL, msg)
            })?;

        let trailers = collected.trailers().cloned().unwrap_or_default();
        let body_bytes = collected.to_bytes();

        // 合并初始响应头与 HTTP/2 Trailers 作为响应元数据
        let mut resp_meta = HashMap::new();
        for (k, v) in &initial_headers {
            if let Ok(s) = v.to_str() {
                resp_meta.insert(k.as_str().to_ascii_lowercase(), s.to_string());
            }
        }
        for (k, v) in &trailers {
            if let Ok(s) = v.to_str() {
                resp_meta.insert(k.as_str().to_ascii_lowercase(), s.to_string());
            }
        }
        let resp_meta_json = metadata_map_to_json(&resp_meta);

        let grpc_status_raw = trailers
            .get("grpc-status")
            .or_else(|| initial_headers.get("grpc-status"))
            .and_then(|v| v.to_str().ok());
        let grpc_message_raw = trailers
            .get("grpc-message")
            .or_else(|| initial_headers.get("grpc-message"))
            .and_then(|v| v.to_str().ok())
            .unwrap_or("");
        let grpc_message = grpc_percent_decode(grpc_message_raw);

        let grpc_status = if let Some(s) = grpc_status_raw {
            s.trim().parse::<i32>().unwrap_or(GRPC_UNKNOWN)
        } else if http_status != StatusCode::OK {
            match http_status.as_u16() {
                400 => GRPC_INTERNAL,
                401 => GRPC_UNAUTHENTICATED,
                403 => GRPC_PERMISSION_DENIED,
                404 => GRPC_UNIMPLEMENTED,
                429 | 502 | 503 | 504 => GRPC_UNAVAILABLE,
                _ => GRPC_UNKNOWN,
            }
        } else {
            GRPC_UNKNOWN
        };

        if grpc_status != GRPC_OK {
            let err_text = if grpc_message.is_empty() {
                format!("gRPC 调用失败 (grpc-status={grpc_status}, http={http_status})")
            } else {
                grpc_message.clone()
            };
            self.record_result(grpc_status, grpc_message, resp_meta_json, err_text.clone());
            return Err((grpc_status, err_text));
        }

        let decoded = if body_bytes.is_empty() {
            Vec::new()
        } else {
            match decode_grpc_frame_with_encoding(&body_bytes, &resp_encoding) {
                Ok(p) => p,
                Err((code, msg)) => {
                    self.record_result(code, msg.clone(), resp_meta_json, msg.clone());
                    return Err((code, msg));
                }
            }
        };

        self.record_result(GRPC_OK, grpc_message, resp_meta_json, String::new());
        Ok(decoded)
    }

    pub fn call_bytes_sync(
        &self,
        path: &str,
        req_bytes: &[u8],
        metadata_json: &str,
    ) -> Result<Vec<u8>, (i32, String)> {
        block_on_rt(self.call_bytes_impl(path, req_bytes, metadata_json))
    }

    pub fn call_bytes_async(
        self: &Arc<Self>,
        path: String,
        req_bytes: Vec<u8>,
        metadata_json: String,
    ) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            self.record_result(
                GRPC_INTERNAL,
                "宿主未提供 AsyncVTable".to_string(),
                "{}".to_string(),
                "宿主未提供 AsyncVTable".to_string(),
            );
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.call_bytes_impl(&path, &req_bytes, &metadata_json).await {
                Ok(bytes) => unsafe {
                    (avt.complete_bin)(tid, bytes.as_ptr(), bytes.len());
                },
                Err((code, msg)) => unsafe {
                    complete_async_error(avt, tid, code, &msg, "gRPC客户端.异步调用字节集");
                },
            }
        });
        tid
    }

    pub unsafe fn call_struct_sync(
        &self,
        path: &str,
        req_arg: &MDataInf,
        resp_arg: &MDataInf,
        metadata_json: &str,
    ) -> bool {
        let Some(req_sarg) = StructArgRef::from_arg(req_arg) else {
            let msg = "请求结构参数无效（未收到有效的 ReflectStructArg）".to_string();
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
            return false;
        };
        let req_bytes = match encode_pb_struct_arg(req_sarg) {
            Ok(b) => b,
            Err(e) => {
                let msg = format!("请求结构 Protobuf 编码失败: {e}");
                self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
                return false;
            }
        };
        let resp_bytes = match self.call_bytes_sync(path, &req_bytes, metadata_json) {
            Ok(b) => b,
            Err(_) => return false,
        };
        let Some(resp_sarg) = StructArgRef::from_arg(resp_arg) else {
            let msg = "响应结构参数无效（未收到有效的 ReflectStructArg）".to_string();
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
            return false;
        };
        if let Err(e) = decode_pb_struct_arg(&resp_bytes, resp_sarg) {
            let msg = format!("响应结构 Protobuf 解码失败: {e}");
            let meta_json = self.response_metadata_json();
            self.record_result(GRPC_INTERNAL, msg.clone(), meta_json, msg);
            return false;
        }
        true
    }
}
