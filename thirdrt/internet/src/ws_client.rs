//! RFC 6455 WebSocket 客户端（WebSocket客户端）。

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use futures_util::{SinkExt, StreamExt};
use rustls::client::danger::{HandshakeSignatureValid, ServerCertVerified, ServerCertVerifier};
use rustls::pki_types::{CertificateDer, ServerName, UnixTime};
use rustls::{DigitallySignedStruct, Error as TlsError, RootCertStore, SignatureScheme};
use tokio::sync::{mpsc, Mutex as AsyncMutex};
use tokio_tungstenite::tungstenite::client::IntoClientRequest;
use tokio_tungstenite::tungstenite::http::{HeaderName, HeaderValue};
use tokio_tungstenite::tungstenite::Message;
use tokio_tungstenite::Connector;

use crate::runtime::{ensure_rustls_provider, tokio_rt};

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

enum WsInbound {
    Text(String),
    Bin(Vec<u8>),
    Closed,
}

struct WsConnHandles {
    out_tx: mpsc::UnboundedSender<Message>,
    in_rx: Arc<AsyncMutex<mpsc::UnboundedReceiver<WsInbound>>>,
}

pub struct WsClientInner {
    connected: AtomicBool,
    insecure_tls: AtomicBool,
    handles: Mutex<Option<WsConnHandles>>,
    last_error: RwLock<String>,
}

impl WsClientInner {
    pub fn new() -> Self {
        ensure_rustls_provider();
        Self {
            connected: AtomicBool::new(false),
            insecure_tls: AtomicBool::new(false),
            handles: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_err(&self, e: &str) {
        *self.last_error.write().unwrap_or_else(|er| er.into_inner()) = e.to_string();
    }

    pub fn last_error(&self) -> String {
        self.last_error.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
        self.insecure_tls.store(insecure, Ordering::Release);
    }

    pub fn is_connected(&self) -> bool {
        self.connected.load(Ordering::Acquire)
    }

    fn build_connector(&self) -> Connector {
        ensure_rustls_provider();
        let cfg = if self.insecure_tls.load(Ordering::Acquire) {
            rustls::ClientConfig::builder()
                .dangerous()
                .with_custom_certificate_verifier(Arc::new(NoCertVerifier))
                .with_no_client_auth()
        } else {
            let mut roots = RootCertStore::empty();
            roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
            rustls::ClientConfig::builder()
                .with_root_certificates(roots)
                .with_no_client_auth()
        };
        Connector::Rustls(Arc::new(cfg))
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
        let (ws_stream, _resp) = tokio::time::timeout(
            Duration::from_millis(timeout_ms.max(200)),
            tokio_tungstenite::connect_async_tls_with_config(req, None, false, Some(connector)),
        )
        .await
        .map_err(|_| "WebSocket 连接超时".to_string())?
        .map_err(|e| e.to_string())?;

        let (mut sink, mut stream) = ws_stream.split();
        let (out_tx, mut out_rx) = mpsc::unbounded_channel::<Message>();
        let (in_tx, in_rx) = mpsc::unbounded_channel::<WsInbound>();
        let pong_tx = out_tx.clone();

        {
            let mut g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
            *g = Some(WsConnHandles {
                out_tx,
                in_rx: Arc::new(AsyncMutex::new(in_rx)),
            });
        }
        self.connected.store(true, Ordering::Release);
        self.set_err("");

        let me_write = Arc::clone(self);
        tokio_rt().spawn(async move {
            while let Some(msg) = out_rx.recv().await {
                let is_close = matches!(msg, Message::Close(_));
                if sink.send(msg).await.is_err() || is_close {
                    break;
                }
            }
            me_write.connected.store(false, Ordering::Release);
        });

        let me_read = Arc::clone(self);
        tokio_rt().spawn(async move {
            while let Some(item) = stream.next().await {
                match item {
                    Ok(Message::Text(t)) => {
                        if in_tx.send(WsInbound::Text(t.to_string())).is_err() {
                            break;
                        }
                    }
                    Ok(Message::Binary(b)) => {
                        if in_tx.send(WsInbound::Bin(b.to_vec())).is_err() {
                            break;
                        }
                    }
                    Ok(Message::Ping(p)) => {
                        let _ = pong_tx.send(Message::Pong(p));
                    }
                    Ok(Message::Close(_)) | Err(_) => break,
                    _ => {}
                }
            }
            me_read.connected.store(false, Ordering::Release);
            let _ = in_tx.send(WsInbound::Closed);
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

    fn get_in_rx(&self) -> Option<Arc<AsyncMutex<mpsc::UnboundedReceiver<WsInbound>>>> {
        let g = self.handles.lock().unwrap_or_else(|e| e.into_inner());
        g.as_ref().map(|h| Arc::clone(&h.in_rx))
    }

    async fn recv_next(
        in_rx: Arc<AsyncMutex<mpsc::UnboundedReceiver<WsInbound>>>,
        timeout_ms: u64,
    ) -> Result<WsInbound, String> {
        let mut guard = in_rx.lock().await;
        let msg = if timeout_ms == 0 {
            guard.recv().await
        } else {
            tokio::time::timeout(Duration::from_millis(timeout_ms), guard.recv())
                .await
                .map_err(|_| "接收超时".to_string())?
        };
        Ok(msg.unwrap_or(WsInbound::Closed))
    }

    pub fn recv_text_sync(&self, timeout_ms: u64) -> String {
        let Some(rx) = self.get_in_rx() else {
            self.set_err("未连接");
            return String::new();
        };
        match tokio_rt().block_on(Self::recv_next(rx, timeout_ms)) {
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

    pub fn recv_text_async(self: &Arc<Self>, timeout_ms: u64) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            let text = match me.get_in_rx() {
                None => {
                    me.set_err("未连接");
                    String::new()
                }
                Some(rx) => match Self::recv_next(rx, timeout_ms).await {
                    Ok(WsInbound::Text(s)) => {
                        me.set_err("");
                        s
                    }
                    Ok(WsInbound::Bin(b)) => {
                        me.set_err("");
                        String::from_utf8_lossy(&b).into_owned()
                    }
                    Ok(WsInbound::Closed) => {
                        me.connected.store(false, Ordering::Release);
                        me.set_err("连接已关闭");
                        String::new()
                    }
                    Err(e) => {
                        me.set_err(&e);
                        String::new()
                    }
                },
            };
            if let Some(avt2) = unsafe { edk::host::async_vtable().as_ref() } {
                unsafe {
                    (avt2.complete_text_utf8)(task_id, text.as_ptr(), text.len());
                }
            }
        });
        task_id
    }

    pub fn recv_bin_sync(&self, timeout_ms: u64) -> Vec<u8> {
        let Some(rx) = self.get_in_rx() else {
            self.set_err("未连接");
            return Vec::new();
        };
        match tokio_rt().block_on(Self::recv_next(rx, timeout_ms)) {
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

    pub fn recv_bin_async(self: &Arc<Self>, timeout_ms: u64) -> i64 {
        let avt = unsafe { edk::host::async_vtable().as_ref() };
        let Some(avt) = avt else {
            return 0;
        };
        let task_id = unsafe { (avt.create_task)() };
        if task_id <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            let bytes = match me.get_in_rx() {
                None => {
                    me.set_err("未连接");
                    Vec::new()
                }
                Some(rx) => match Self::recv_next(rx, timeout_ms).await {
                    Ok(WsInbound::Bin(b)) => {
                        me.set_err("");
                        b
                    }
                    Ok(WsInbound::Text(s)) => {
                        me.set_err("");
                        s.into_bytes()
                    }
                    Ok(WsInbound::Closed) => {
                        me.connected.store(false, Ordering::Release);
                        me.set_err("连接已关闭");
                        Vec::new()
                    }
                    Err(e) => {
                        me.set_err(&e);
                        Vec::new()
                    }
                },
            };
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
