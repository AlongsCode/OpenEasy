//! 原生 HTTP/2 gRPC 服务端（`GrpcServerInner`），支持明文 h2c 与 TLS ALPN `h2`。

use core::convert::Infallible;
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, AtomicU16, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

use http::{Method, Request, Response};
use http_body_util::BodyExt;
use hyper::body::Incoming;
use hyper::server::conn::http2 as h2_server;
use hyper::service::service_fn;
use hyper_util::rt::{TokioExecutor, TokioIo};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{watch, Notify};
use tokio::time::timeout;
use tokio_rustls::TlsAcceptor;

use crate::runtime::tokio_rt;

use super::registry::{global_grpc_handlers, invoke_auto_method, normalize_grpc_path, GrpcHandler};
use super::transport::{
    build_grpc_error_response, build_grpc_ok_response, load_h2_tls_acceptor, normalize_listen_addr,
    GrpcBody,
};
use super::wire::{
    block_on_rt, decode_grpc_frame_with_encoding, GRPC_INTERNAL, GRPC_INVALID_ARGUMENT,
    GRPC_RESOURCE_EXHAUSTED, GRPC_UNIMPLEMENTED, MAX_GRPC_MESSAGE_BYTES,
};

pub struct GrpcServerInner {
    explicit_handlers: RwLock<BTreeMap<String, GrpcHandler>>,
    running: AtomicBool,
    bound_port: AtomicU16,
    active_conns: AtomicUsize,
    drain_notify: Notify,
    stop_tx: Mutex<Option<watch::Sender<bool>>>,
    last_error: RwLock<String>,
}

impl GrpcServerInner {
    pub fn new() -> Self {
        Self {
            explicit_handlers: RwLock::new(BTreeMap::new()),
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            active_conns: AtomicUsize::new(0),
            drain_notify: Notify::new(),
            stop_tx: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_last_error(&self, msg: &str) {
        *self.last_error.write().unwrap_or_else(|e| e.into_inner()) = msg.to_string();
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    /// 显式向当前服务器实例注册处理器（优先级高于全局 `@gRPC方法` 表）。
    pub fn register_handler(&self, path: &str, handler: GrpcHandler) {
        let norm = normalize_grpc_path(path);
        self.explicit_handlers
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .insert(norm, handler);
    }

    fn lookup_handler(&self, path: &str) -> Option<GrpcHandler> {
        if let Some(h) = self
            .explicit_handlers
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .get(path)
            .cloned()
        {
            return Some(h);
        }
        global_grpc_handlers()
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .get(path)
            .cloned()
    }

    pub fn method_names(&self) -> Vec<String> {
        let mut set = BTreeSet::new();
        for k in global_grpc_handlers()
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .keys()
        {
            set.insert(k.clone());
        }
        for k in self
            .explicit_handlers
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .keys()
        {
            set.insert(k.clone());
        }
        set.into_iter().collect()
    }

    pub fn method_count(&self) -> usize {
        self.method_names().len()
    }

    pub fn methods_json(&self) -> String {
        serde_json::to_string(&self.method_names()).unwrap_or_else(|_| "[]".to_string())
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn port(&self) -> u16 {
        self.bound_port.load(Ordering::Acquire)
    }

    /// 启动 HTTP/2 gRPC 服务器（支持明文 h2c 与提供证书/私钥时的 TLS ALPN `h2`）。
    pub fn start(
        self: &Arc<Self>,
        listen_addr: &str,
        cert_file: &str,
        key_file: &str,
    ) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        self.set_last_error("");

        let cert_t = cert_file.trim();
        let key_t = key_file.trim();
        let tls = if !cert_t.is_empty() || !key_t.is_empty() {
            if cert_t.is_empty() || key_t.is_empty() {
                self.set_last_error("启用 TLS 时必须同时提供证书文件与私钥文件");
                return false;
            }
            match load_h2_tls_acceptor(cert_t, key_t) {
                Ok(a) => Some(a),
                Err(e) => {
                    self.set_last_error(&e);
                    return false;
                }
            }
        } else {
            None
        };

        let bind_addr = normalize_listen_addr(listen_addr);
        let listener = match block_on_rt(TcpListener::bind(&bind_addr)) {
            Ok(l) => l,
            Err(e) => {
                self.set_last_error(&format!("绑定 gRPC 监听地址 {bind_addr} 失败: {e}"));
                return false;
            }
        };
        let actual_port = listener.local_addr().map(|a| a.port()).unwrap_or(0);
        self.bound_port.store(actual_port, Ordering::Release);
        self.running.store(true, Ordering::Release);

        let (stop_tx, mut stop_rx) = watch::channel(false);
        *self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()) = Some(stop_tx);

        let server = Arc::clone(self);
        tokio_rt().spawn(async move {
            loop {
                tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                    }
                    accepted = listener.accept() => {
                        match accepted {
                            Ok((stream, peer)) => {
                                let _ = stream.set_nodelay(true);
                                let srv = Arc::clone(&server);
                                let tls_clone = tls.clone();
                                let conn_stop_rx = stop_rx.clone();
                                tokio::spawn(async move {
                                    srv.active_conns.fetch_add(1, Ordering::AcqRel);
                                    serve_grpc_h2_conn(Arc::clone(&srv), stream, peer, tls_clone, conn_stop_rx).await;
                                    if srv.active_conns.fetch_sub(1, Ordering::AcqRel) == 1 {
                                        srv.drain_notify.notify_waiters();
                                    }
                                });
                            }
                            Err(_) => break,
                        }
                    }
                }
            }
            server.running.store(false, Ordering::Release);
        });
        true
    }

    /// 优雅停止 gRPC 服务器（停止接收新连接并向活跃 HTTP/2 连接发送 GOAWAY）。
    pub fn stop(&self) {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
        }
        if self.active_conns.load(Ordering::Acquire) == 0 {
            return;
        }
        let _ = block_on_rt(async {
            let deadline = Instant::now() + Duration::from_millis(1500);
            while self.active_conns.load(Ordering::Acquire) > 0 {
                let Some(rem) = deadline.checked_duration_since(Instant::now()) else {
                    break;
                };
                let _ = timeout(rem, self.drain_notify.notified()).await;
            }
        });
    }
}

impl Drop for GrpcServerInner {
    fn drop(&mut self) {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
        }
    }
}

async fn serve_grpc_h2_conn(
    server: Arc<GrpcServerInner>,
    stream: TcpStream,
    _peer: SocketAddr,
    tls: Option<TlsAcceptor>,
    mut stop_rx: watch::Receiver<bool>,
) {
    let svc = service_fn(move |req: Request<Incoming>| {
        let srv = Arc::clone(&server);
        async move { Ok::<_, Infallible>(handle_grpc_request(srv, req).await) }
    });

    if let Some(acceptor) = tls {
        let Ok(tls_stream) = acceptor.accept(stream).await else {
            return;
        };
        let io = TokioIo::new(tls_stream);
        let conn = h2_server::Builder::new(TokioExecutor::new()).serve_connection(io, svc);
        tokio::pin!(conn);
        tokio::select! {
            _ = &mut conn => {}
            _ = stop_rx.changed() => {
                conn.as_mut().graceful_shutdown();
                let _ = timeout(Duration::from_millis(1000), &mut conn).await;
            }
        }
    } else {
        let io = TokioIo::new(stream);
        let conn = h2_server::Builder::new(TokioExecutor::new()).serve_connection(io, svc);
        tokio::pin!(conn);
        tokio::select! {
            _ = &mut conn => {}
            _ = stop_rx.changed() => {
                conn.as_mut().graceful_shutdown();
                let _ = timeout(Duration::from_millis(1000), &mut conn).await;
            }
        }
    }
}

async fn collect_incoming_limited(
    mut body: Incoming,
    max_bytes: usize,
) -> Result<Vec<u8>, (i32, String)> {
    let mut out = Vec::new();
    while let Some(next) = body.frame().await {
        let frame = next.map_err(|e| (GRPC_INTERNAL, format!("读取 gRPC 请求流失败: {e}")))?;
        if let Ok(data) = frame.into_data() {
            if out.len().saturating_add(data.len()) > max_bytes {
                return Err((
                    GRPC_RESOURCE_EXHAUSTED,
                    format!("gRPC 请求体超过最大限制 ({max_bytes} 字节)"),
                ));
            }
            out.extend_from_slice(&data);
        }
    }
    Ok(out)
}

async fn handle_grpc_request(
    server: Arc<GrpcServerInner>,
    req: Request<Incoming>,
) -> Response<GrpcBody> {
    if req.method() != Method::POST {
        return build_grpc_error_response(
            GRPC_UNIMPLEMENTED,
            &format!("gRPC 仅支持 POST 方法，收到: {}", req.method()),
        );
    }

    let content_type = req
        .headers()
        .get("content-type")
        .and_then(|v| v.to_str().ok())
        .unwrap_or("")
        .to_ascii_lowercase();
    if !content_type.starts_with("application/grpc") {
        return build_grpc_error_response(
            GRPC_INVALID_ARGUMENT,
            &format!("无效的 gRPC Content-Type: {content_type}"),
        );
    }

    let path = req.uri().path().to_string();
    let Some(handler) = server.lookup_handler(&path) else {
        return build_grpc_error_response(
            GRPC_UNIMPLEMENTED,
            &format!("未注册的 gRPC 方法: {path}"),
        );
    };

    let grpc_encoding = req
        .headers()
        .get("grpc-encoding")
        .and_then(|v| v.to_str().ok())
        .unwrap_or("identity")
        .to_string();

    let mut metadata = HashMap::new();
    for (k, v) in req.headers() {
        let key = k.as_str().to_ascii_lowercase();
        if matches!(
            key.as_str(),
            "content-type"
                | "te"
                | "user-agent"
                | "content-length"
                | "grpc-encoding"
                | "grpc-accept-encoding"
        ) {
            continue;
        }
        if let Ok(s) = v.to_str() {
            metadata.insert(key, s.to_string());
        }
    }

    let raw_body = match collect_incoming_limited(req.into_body(), MAX_GRPC_MESSAGE_BYTES + 5).await
    {
        Ok(b) => b,
        Err((code, msg)) => return build_grpc_error_response(code, &msg),
    };

    let payload = match decode_grpc_frame_with_encoding(&raw_body, &grpc_encoding) {
        Ok(p) => p,
        Err((code, msg)) => return build_grpc_error_response(code, &msg),
    };

    let result = match handler {
        GrpcHandler::Auto(auto_m) => invoke_auto_method(auto_m, payload, metadata).await,
        GrpcHandler::Custom(f) => tokio::task::spawn_blocking(move || f(&payload, &metadata))
            .await
            .unwrap_or_else(|e| Err((GRPC_INTERNAL, format!("自定义 gRPC 处理器异常: {e}")))),
    };

    match result {
        Ok(resp_bytes) => build_grpc_ok_response(&resp_bytes),
        Err((code, msg)) => build_grpc_error_response(code, &msg),
    }
}
