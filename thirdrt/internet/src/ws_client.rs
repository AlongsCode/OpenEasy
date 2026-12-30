//! RFC 6455 WebSocket 客户端（WebSocket客户端）。
//!
//! 针对数千条并发 `ws://` / `wss://` 长连接心跳场景深度优化：
//! - 全局 `OnceLock` 缓存安全/跳过校验两套 `Arc<rustls::ClientConfig>`，零重复根证书构建并开启 TLS 会话复用；
//! - `WebSocketConfig` 读写初始缓冲收紧至 8 KiB + `TCP_NODELAY`，相比默认 128 KiB 节省 16× 初始内存（仍支持最大 64 MiB 单消息）；
//! - 每连接仅 1 个统一 Tokio I/O 驱动任务（取消 `split()` 的 `BiLock` 与双任务开销）；
//! - 内置原生 Tokio 定时心跳（支持 RFC 6455 Ping 帧或自定义文本帧，连接前后均可动态热更新，零易语言协程开销）；
//! - 有界环形接收队列（上限 4096）防止只挂心跳不读取导致内存无限增长，并支持已有缓冲消息零 spawn 异步快路径。

use std::collections::VecDeque;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::Duration;

use futures_util::{SinkExt, StreamExt};
use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
use rustls::pki_types::{CertificateDer, ServerName, UnixTime};
use rustls::{DigitallySignedStruct, Error as TlsError, RootCertStore, SignatureScheme};
use tokio::sync::{mpsc, watch, Mutex as AsyncMutex, Notify};
use tokio_tungstenite::tungstenite::client::IntoClientRequest;
use tokio_tungstenite::tungstenite::http::{HeaderName, HeaderValue};
use tokio_tungstenite::tungstenite::protocol::WebSocketConfig;
use tokio_tungstenite::tungstenite::Message;
use tokio_tungstenite::Connector;

use crate::runtime::{ensure_rustls_provider, tokio_rt};

const MAX_INBOUND_QUEUE: usize = 4096;
const WS_IO_BUF_SIZE: usize = 8 * 1024;
const WS_SEND_TIMEOUT: Duration = Duration::from_secs(30);
const WS_CLOSE_TIMEOUT: Duration = Duration::from_secs(2);

static SECURE_TLS_CONFIG: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
static INSECURE_TLS_CONFIG: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();

#[derive(Debug)]
struct NoCertVerifier;

impl ServerCertVerifier for NoCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &CertificateDer<'_>,
        _intermediates: &[CertificateDer<'_>],
        _server_name: &ServerName<'_>,
        _ocsp_response: &[u8],
        _now: UnixTime,
    ) -> Result<ServerCertVerified, TlsError> {
        Ok(ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &CertificateDer<'_>,
        _dss: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, TlsError> {
        Ok(HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &CertificateDer<'_>,
        _dss: &DigitallySignedStruct,
    ) -> Result<HandshakeSignatureValid, TlsError> {
        Ok(HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> {
        #[allow(deprecated)]
        rustls::crypto::ring::default_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

pub(crate) fn secure_tls_config() -> Arc<rustls::ClientConfig> {
    Arc::clone(SECURE_TLS_CONFIG.get_or_init(|| {
        ensure_rustls_provider();
        let mut roots = RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        Arc::new(
            rustls::ClientConfig::builder()
                .with_root_certificates(roots)
                .with_no_client_auth(),
        )
    }))
}

pub(crate) fn insecure_tls_config() -> Arc<rustls::ClientConfig> {
    Arc::clone(INSECURE_TLS_CONFIG.get_or_init(|| {
        ensure_rustls_provider();
        Arc::new(
            rustls::ClientConfig::builder()
                .dangerous()
                .with_custom_certificate_verifier(Arc::new(NoCertVerifier))
                .with_no_client_auth(),
        )
    }))
}

pub(crate) fn compact_ws_config() -> WebSocketConfig {
    WebSocketConfig::default()
        .read_buffer_size(WS_IO_BUF_SIZE)
        .write_buffer_size(WS_IO_BUF_SIZE)
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
struct HeartbeatConfig {
    interval_ms: u64,
    payload: String,
    text_mode: bool,
}

fn build_hb_interval(cfg: &HeartbeatConfig) -> Option<tokio::time::Interval> {
    if cfg.interval_ms == 0 {
        return None;
    }
    let period = Duration::from_millis(cfg.interval_ms.max(100));
    let mut iv = tokio::time::interval_at(tokio::time::Instant::now() + period, period);
    iv.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
    Some(iv)
}

enum WsInbound {
    Text(String),
    Bin(Vec<u8>),
    Closed,
}

struct InboundQueueState {
    buf: VecDeque<WsInbound>,
    closed: bool,
}

struct InboundQueue {
    state: Mutex<InboundQueueState>,
    notify: Notify,
    recv_lock: AsyncMutex<()>,
}

impl InboundQueue {
    fn new() -> Self {
        Self {
            state: Mutex::new(InboundQueueState {
                buf: VecDeque::new(),
                closed: false,
            }),
            notify: Notify::new(),
            recv_lock: AsyncMutex::new(()),
        }
    }

    fn push(&self, msg: WsInbound) {
        {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            if st.buf.len() >= MAX_INBOUND_QUEUE {
                st.buf.pop_front();
            }
            st.buf.push_back(msg);
        }
        self.notify.notify_one();
    }

    fn mark_closed(&self) {
        {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.closed = true;
        }
        self.notify.notify_waiters();
    }

    fn try_pop(&self) -> Option<WsInbound> {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(m) = st.buf.pop_front() {
            Some(m)
        } else if st.closed {
            Some(WsInbound::Closed)
        } else {
            None
        }
    }

    fn try_pop_uncontended(&self) -> Option<WsInbound> {
        let _guard = self.recv_lock.try_lock().ok()?;
        self.try_pop()
    }

    async fn recv_next(&self, timeout_ms: u64) -> Result<WsInbound, String> {
        let _guard = self.recv_lock.lock().await;
        let deadline = if timeout_ms == 0 {
            None
        } else {
            Some(tokio::time::Instant::now() + Duration::from_millis(timeout_ms))
        };
        loop {
            let notified = self.notify.notified();
            tokio::pin!(notified);
            notified.as_mut().enable();
            if let Some(msg) = self.try_pop() {
                return Ok(msg);
            }
            match deadline {
                None => notified.await,
                Some(dl) => {
                    tokio::time::timeout_at(dl, notified)
                        .await
                        .map_err(|_| "接收超时".to_string())?;
                }
            }
        }
    }
}

struct WsConnHandles {
    out_tx: mpsc::UnboundedSender<Message>,
    inbound: Arc<InboundQueue>,
}

pub struct WsClientInner {
    connected: AtomicBool,
    insecure_tls: AtomicBool,
    has_error: AtomicBool,
    active_conn_id: AtomicU64,
    heartbeat_tx: watch::Sender<HeartbeatConfig>,
    handles: Mutex<Option<WsConnHandles>>,
    last_error: RwLock<String>,
}

impl WsClientInner {
    pub fn new() -> Self {
        ensure_rustls_provider();
        let (heartbeat_tx, _rx) = watch::channel(HeartbeatConfig::default());
        Self {
            connected: AtomicBool::new(false),
            insecure_tls: AtomicBool::new(false),
            has_error: AtomicBool::new(false),
            active_conn_id: AtomicU64::new(0),
            heartbeat_tx,
            handles: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_err(&self, e: &str) {
        if e.is_empty() {
            if self.has_error.load(Ordering::Acquire) {
                let mut g = self.last_error.write().unwrap_or_else(|er| er.into_inner());
                g.clear();
                self.has_error.store(false, Ordering::Release);
            }
        } else {
            let mut g = self.last_error.write().unwrap_or_else(|er| er.into_inner());
            *g = e.to_string();
            self.has_error.store(true, Ordering::Release);
        }
    }

    pub fn last_error(&self) -> String {
        if !self.has_error.load(Ordering::Acquire) {
            return String::new();
        }
        self.last_error.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
        self.insecure_tls.store(insecure, Ordering::Release);
    }

    pub fn set_auto_heartbeat(&self, interval_ms: i32, payload: &str, text_mode: bool) {
        let cfg = if interval_ms <= 0 {
            HeartbeatConfig::default()
        } else {
            HeartbeatConfig {
                interval_ms: (interval_ms as u64).max(100),
                payload: payload.to_string(),
                text_mode,
            }
        };
        let _ = self.heartbeat_tx.send_replace(cfg);
    }

    pub fn is_connected(&self) -> bool {
        self.connected.load(Ordering::Acquire)
    }

    fn build_connector(&self) -> Connector {
        if self.insecure_tls.load(Ordering::Acquire) {
            Connector::Rustls(insecure_tls_config())
        } else {
            Connector::Rustls(secure_tls_config())
        }
    }

    async fn connect_internal(
        self: &Arc<Self>,
        url: String,
        extra_headers: String,
        timeout_ms: u64,
    ) -> Result<(), String> {
        self.close();
        let mut req = url.into_client_request().map_err(|e| e.to_string())?;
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
                    req.headers_mut().insert(hn, hv);
                }
            }
        }
        let connector = self.build_connector();
        let (mut ws_stream, _resp) = tokio::time::timeout(
            Duration::from_millis(timeout_ms.max(200)),
            tokio_tungstenite::connect_async_tls_with_config(
                req,
                Some(compact_ws_config()),
                true,
                Some(connector),
            ),
        )
        .await
        .map_err(|_| "WebSocket 连接超时".to_string())?
        .map_err(|e| e.to_string())?;

        let (out_tx, mut out_rx) = mpsc::unbounded_channel::<Message>();
        let inbound = Arc::new(InboundQueue::new());
        let conn_id = self.active_conn_id.fetch_add(1, Ordering::AcqRel).wrapping_add(1);
        let mut hb_rx = self.heartbeat_tx.subscribe();

        {
            let mut g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
            *g = Some(WsConnHandles {
                out_tx,
                inbound: Arc::clone(&inbound),
            });
        }
        self.connected.store(true, Ordering::Release);
        self.set_err("");

        let me_weak = Arc::downgrade(self);
        tokio_rt().spawn(async move {
            let mut hb_cfg = hb_rx.borrow_and_update().clone();
            let mut hb_interval = build_hb_interval(&hb_cfg);

            loop {
                tokio::select! {
                    biased;

                    maybe_out = out_rx.recv() => {
                        let Some(msg) = maybe_out else {
                            break;
                        };
                        let is_close = matches!(msg, Message::Close(_));
                        let send_timeout = if is_close { WS_CLOSE_TIMEOUT } else { WS_SEND_TIMEOUT };
                        let send_res = tokio::time::timeout(send_timeout, ws_stream.send(msg)).await;
                        if is_close || !matches!(send_res, Ok(Ok(()))) {
                            break;
                        }
                    }

                    maybe_in = ws_stream.next() => {
                        match maybe_in {
                            Some(Ok(Message::Text(t))) => {
                                inbound.push(WsInbound::Text(t.to_string()));
                            }
                            Some(Ok(Message::Binary(b))) => {
                                inbound.push(WsInbound::Bin(b.to_vec()));
                            }
                            Some(Ok(Message::Ping(p))) => {
                                let pong_res = tokio::time::timeout(
                                    WS_SEND_TIMEOUT,
                                    ws_stream.send(Message::Pong(p)),
                                ).await;
                                if !matches!(pong_res, Ok(Ok(()))) {
                                    break;
                                }
                            }
                            Some(Ok(Message::Pong(_))) | Some(Ok(Message::Frame(_))) => {}
                            Some(Ok(Message::Close(_))) | Some(Err(_)) | None => {
                                break;
                            }
                        }
                    }

                    hb_changed = hb_rx.changed() => {
                        match hb_changed {
                            Ok(()) => {
                                hb_cfg = hb_rx.borrow_and_update().clone();
                                hb_interval = build_hb_interval(&hb_cfg);
                            }
                            Err(_) => break,
                        }
                    }

                    _ = async {
                        if let Some(iv) = hb_interval.as_mut() {
                            iv.tick().await;
                        } else {
                            std::future::pending::<()>().await;
                        }
                    } => {
                        let hb_msg = if hb_cfg.text_mode {
                            Message::Text(hb_cfg.payload.clone().into())
                        } else {
                            Message::Ping(hb_cfg.payload.as_bytes().to_vec().into())
                        };
                        let send_res = tokio::time::timeout(
                            WS_SEND_TIMEOUT,
                            ws_stream.send(hb_msg),
                        ).await;
                        if !matches!(send_res, Ok(Ok(()))) {
                            break;
                        }
                    }
                }
            }

            if let Some(me) = me_weak.upgrade() {
                if me.active_conn_id.load(Ordering::Acquire) == conn_id {
                    me.connected.store(false, Ordering::Release);
                }
            }
            inbound.mark_closed();
        });

        Ok(())
    }

    pub fn connect_sync(self: &Arc<Self>, url: &str, extra_headers: &str, timeout_ms: u64) -> bool {
        match tokio_rt().block_on(self.connect_internal(
            url.to_string(),
            extra_headers.to_string(),
            timeout_ms,
        )) {
            Ok(()) => true,
            Err(e) => {
                self.set_err(&e);
                false
            }
        }
    }

    pub fn connect_async(self: &Arc<Self>, url: &str, extra_headers: &str, timeout_ms: u64) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        let url = url.to_string();
        let extra = extra_headers.to_string();
        tokio_rt().spawn(async move {
            let ok = match me.connect_internal(url, extra, timeout_ms).await {
                Ok(()) => 1i64,
                Err(e) => {
                    me.set_err(&e);
                    0i64
                }
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_i64)(task_id, ok);
                }
            }
        });
        task_id
    }

    pub fn send_text(&self, text: &str) -> bool {
        let g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(h) = g.as_ref() {
            h.out_tx.send(Message::Text(text.to_string().into())).is_ok()
        } else {
            false
        }
    }

    pub fn send_bin(&self, data: &[u8]) -> bool {
        let g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(h) = g.as_ref() {
            h.out_tx.send(Message::Binary(data.to_vec().into())).is_ok()
        } else {
            false
        }
    }

    pub fn send_ping(&self, data: &[u8]) -> bool {
        let g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(h) = g.as_ref() {
            h.out_tx.send(Message::Ping(data.to_vec().into())).is_ok()
        } else {
            false
        }
    }

    fn get_inbound(&self) -> Option<Arc<InboundQueue>> {
        let g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
        g.as_ref().map(|h| Arc::clone(&h.inbound))
    }

    fn handle_inbound_text(&self, msg: Result<WsInbound, String>) -> String {
        match msg {
            Ok(WsInbound::Text(s)) => {
                self.set_err("");
                s
            }
            Ok(WsInbound::Bin(b)) => {
                self.set_err("");
                String::from_utf8_lossy(&b).into_owned()
            }
            Ok(WsInbound::Closed) => {
                self.connected.store(false, Ordering::Release);
                self.set_err("连接已关闭");
                String::new()
            }
            Err(e) => {
                self.set_err(&e);
                String::new()
            }
        }
    }

    fn handle_inbound_bin(&self, msg: Result<WsInbound, String>) -> Vec<u8> {
        match msg {
            Ok(WsInbound::Bin(b)) => {
                self.set_err("");
                b
            }
            Ok(WsInbound::Text(s)) => {
                self.set_err("");
                s.into_bytes()
            }
            Ok(WsInbound::Closed) => {
                self.connected.store(false, Ordering::Release);
                self.set_err("连接已关闭");
                Vec::new()
            }
            Err(e) => {
                self.set_err(&e);
                Vec::new()
            }
        }
    }

    pub fn recv_text_sync(&self, timeout_ms: u64) -> String {
        let Some(inbound) = self.get_inbound() else {
            self.set_err("未连接");
            return String::new();
        };
        if let Some(msg) = inbound.try_pop_uncontended() {
            return self.handle_inbound_text(Ok(msg));
        }
        let res = tokio_rt().block_on(inbound.recv_next(timeout_ms));
        self.handle_inbound_text(res)
    }

    pub fn recv_text_async(self: &Arc<Self>, timeout_ms: u64) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let Some(inbound) = self.get_inbound() else {
            self.set_err("未连接");
            unsafe {
                (avt.complete_text_utf8)(task_id, core::ptr::null(), 0);
            }
            return task_id;
        };
        if let Some(msg) = inbound.try_pop_uncontended() {
            let text = self.handle_inbound_text(Ok(msg));
            unsafe {
                (avt.complete_text_utf8)(task_id, text.as_ptr(), text.len());
            }
            return task_id;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            let text = me.handle_inbound_text(inbound.recv_next(timeout_ms).await);
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_text_utf8)(task_id, text.as_ptr(), text.len());
                }
            }
        });
        task_id
    }

    pub fn recv_bin_sync(&self, timeout_ms: u64) -> Vec<u8> {
        let Some(inbound) = self.get_inbound() else {
            self.set_err("未连接");
            return Vec::new();
        };
        if let Some(msg) = inbound.try_pop_uncontended() {
            return self.handle_inbound_bin(Ok(msg));
        }
        let res = tokio_rt().block_on(inbound.recv_next(timeout_ms));
        self.handle_inbound_bin(res)
    }

    pub fn recv_bin_async(self: &Arc<Self>, timeout_ms: u64) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let Some(inbound) = self.get_inbound() else {
            self.set_err("未连接");
            unsafe {
                (avt.complete_bin)(task_id, core::ptr::null(), 0);
            }
            return task_id;
        };
        if let Some(msg) = inbound.try_pop_uncontended() {
            let bytes = self.handle_inbound_bin(Ok(msg));
            unsafe {
                (avt.complete_bin)(task_id, bytes.as_ptr(), bytes.len());
            }
            return task_id;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            let bytes = me.handle_inbound_bin(inbound.recv_next(timeout_ms).await);
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_bin)(task_id, bytes.as_ptr(), bytes.len());
                }
            }
        });
        task_id
    }

    pub fn close(&self) -> bool {
        let had = self.handles.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.connected.store(false, Ordering::Release);
        if let Some(h) = had {
            let _ = h.out_tx.send(Message::Close(None));
            true
        } else {
            false
        }
    }
}

impl Drop for WsClientInner {
    fn drop(&mut self) {
        self.close();
    }
}
