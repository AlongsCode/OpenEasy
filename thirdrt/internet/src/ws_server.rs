//! RFC 6455 WebSocket 服务器（WebSocket服务器）。

use core::ffi::c_char;
use std::collections::{HashMap, HashSet};
use std::ffi::CString;
use std::sync::atomic::{AtomicBool, AtomicI64, AtomicU16, Ordering};
use std::sync::{Arc, Mutex, RwLock};

use base64::engine::general_purpose::STANDARD as B64_STD;
use base64::Engine as _;
use futures_util::{SinkExt, StreamExt};
use sha1::{Digest, Sha1};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, watch};
use tokio_tungstenite::tungstenite::Message;

use crate::runtime::tokio_rt;

/// WebSocket 事件回调签名（对齐易语言子程序 `文本型` 参数传槽指针 `char**` ABI）：
/// `extern "system" fn(event_kind: i32, client_id: i64, text_slot: *const *const c_char)`
/// - `event_kind = 1`: 客户连接
/// - `event_kind = 2`: 收到文本消息
/// - `event_kind = 3`: 客户断开
/// - `event_kind = 4`: 收到二进制消息（text 传递 Base64 编码）
pub type PfnWsEventCallback =
    extern "system" fn(event_kind: i32, client_id: i64, text_slot: *const *const c_char);

struct WsClientEntry {
    tx: mpsc::UnboundedSender<Message>,
    channels: HashSet<String>,
    attrs: HashMap<String, String>,
}

pub struct WsServerInner {
    running: AtomicBool,
    bound_port: AtomicU16,
    next_client_id: AtomicI64,
    stop_tx: Mutex<Option<watch::Sender<bool>>>,
    clients: RwLock<HashMap<i64, WsClientEntry>>,
    channels: RwLock<HashMap<String, HashSet<i64>>>,
}

impl WsServerInner {
    pub fn new() -> Self {
        Self {
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            next_client_id: AtomicI64::new(1),
            stop_tx: Mutex::new(None),
            clients: RwLock::new(HashMap::new()),
            channels: RwLock::new(HashMap::new()),
        }
    }

    pub fn start(
        self: &Arc<Self>,
        port: u16,
        callback: Option<PfnWsEventCallback>,
        host: &str,
    ) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        let bind_host = if host.is_empty() { "0.0.0.0" } else { host };
        let addr = format!("{bind_host}:{port}");
        let rt = tokio_rt();
        let listener = match rt.block_on(TcpListener::bind(&addr)) {
            Ok(l) => l,
            Err(_) => return false,
        };
        let actual_port = listener.local_addr().map(|a| a.port()).unwrap_or(port);
        self.bound_port.store(actual_port, Ordering::Release);
        self.running.store(true, Ordering::Release);

        let (stop_tx, mut stop_rx) = watch::channel(false);
        *self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()) = Some(stop_tx);

        let server = Arc::clone(self);
        rt.spawn(async move {
            loop {
                tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                    }
                    accepted = listener.accept() => {
                        match accepted {
                            Ok((stream, _peer)) => {
                                let _ = stream.set_nodelay(true);
                                let srv = Arc::clone(&server);
                                tokio::spawn(async move {
                                    handle_ws_conn(srv, stream, callback).await;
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

    pub fn stop(&self) -> bool {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        {
            let clients = self.clients.read().unwrap_or_else(|e| e.into_inner());
            for c in clients.values() {
                let _ = c.tx.send(Message::Close(None));
            }
        }
        if let Some(tx) = tx {
            let _ = tx.send(true);
            true
        } else {
            false
        }
    }

    pub fn port(&self) -> u16 {
        self.bound_port.load(Ordering::Acquire)
    }

    pub fn send_text(&self, client_id: i64, text: &str) -> bool {
        let g = self.clients.read().unwrap_or_else(|e| e.into_inner());
        if let Some(c) = g.get(&client_id) {
            c.tx.send(Message::Text(text.to_string().into())).is_ok()
        } else {
            false
        }
    }

    pub fn send_bin(&self, client_id: i64, data: &[u8]) -> bool {
        let g = self.clients.read().unwrap_or_else(|e| e.into_inner());
        if let Some(c) = g.get(&client_id) {
            c.tx.send(Message::Binary(data.to_vec().into())).is_ok()
        } else {
            false
        }
    }

    pub fn disconnect(&self, client_id: i64) -> bool {
        let g = self.clients.read().unwrap_or_else(|e| e.into_inner());
        if let Some(c) = g.get(&client_id) {
            c.tx.send(Message::Close(None)).is_ok()
        } else {
            false
        }
    }

    pub fn join_channel(&self, client_id: i64, channel: &str) -> bool {
        {
            let mut clients = self.clients.write().unwrap_or_else(|e| e.into_inner());
            let Some(c) = clients.get_mut(&client_id) else {
                return false;
            };
            c.channels.insert(channel.to_string());
        }
        let mut chs = self.channels.write().unwrap_or_else(|e| e.into_inner());
        chs.entry(channel.to_string()).or_default().insert(client_id);
        true
    }

    pub fn leave_channel(&self, client_id: i64, channel: &str) -> bool {
        {
            let mut clients = self.clients.write().unwrap_or_else(|e| e.into_inner());
            if let Some(c) = clients.get_mut(&client_id) {
                c.channels.remove(channel);
            }
        }
        let mut chs = self.channels.write().unwrap_or_else(|e| e.into_inner());
        if let Some(set) = chs.get_mut(channel) {
            set.remove(&client_id);
            if set.is_empty() {
                chs.remove(channel);
            }
        }
        true
    }

    pub fn broadcast_channel(&self, channel: &str, text: &str) -> i32 {
        let ids: Vec<i64> = {
            let chs = self.channels.read().unwrap_or_else(|e| e.into_inner());
            chs.get(channel)
                .map(|s| s.iter().copied().collect())
                .unwrap_or_default()
        };
        let clients = self.clients.read().unwrap_or_else(|e| e.into_inner());
        let mut count = 0i32;
        for id in ids {
            if let Some(c) = clients.get(&id) {
                if c.tx.send(Message::Text(text.to_string().into())).is_ok() {
                    count += 1;
                }
            }
        }
        count
    }

    pub fn broadcast_channel_bin(&self, channel: &str, data: &[u8]) -> i32 {
        let ids: Vec<i64> = {
            let chs = self.channels.read().unwrap_or_else(|e| e.into_inner());
            chs.get(channel)
                .map(|s| s.iter().copied().collect())
                .unwrap_or_default()
        };
        let clients = self.clients.read().unwrap_or_else(|e| e.into_inner());
        let mut count = 0i32;
        for id in ids {
            if let Some(c) = clients.get(&id) {
                if c.tx.send(Message::Binary(data.to_vec().into())).is_ok() {
                    count += 1;
                }
            }
        }
        count
    }

    pub fn broadcast_all(&self, text: &str) -> i32 {
        let clients = self.clients.read().unwrap_or_else(|e| e.into_inner());
        let mut count = 0i32;
        for c in clients.values() {
            if c.tx.send(Message::Text(text.to_string().into())).is_ok() {
                count += 1;
            }
        }
        count
    }

    pub fn client_count(&self) -> i32 {
        self.clients.read().unwrap_or_else(|e| e.into_inner()).len() as i32
    }

    pub fn channel_count(&self, channel: &str) -> i32 {
        self.channels
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .get(channel)
            .map(|s| s.len() as i32)
            .unwrap_or(0)
    }

    pub fn set_attr(&self, client_id: i64, key: &str, val: &str) -> bool {
        let mut clients = self.clients.write().unwrap_or_else(|e| e.into_inner());
        let Some(c) = clients.get_mut(&client_id) else {
            return false;
        };
        c.attrs.insert(key.to_string(), val.to_string());
        true
    }

    pub fn get_attr(&self, client_id: i64, key: &str) -> String {
        let clients = self.clients.read().unwrap_or_else(|e| e.into_inner());
        clients
            .get(&client_id)
            .and_then(|c| c.attrs.get(key))
            .cloned()
            .unwrap_or_default()
    }

    fn remove_client(&self, client_id: i64) {
        let ch_names: Vec<String> = {
            let mut clients = self.clients.write().unwrap_or_else(|e| e.into_inner());
            clients
                .remove(&client_id)
                .map(|c| c.channels.into_iter().collect())
                .unwrap_or_default()
        };
        if !ch_names.is_empty() {
            let mut chs = self.channels.write().unwrap_or_else(|e| e.into_inner());
            for ch in ch_names {
                if let Some(set) = chs.get_mut(&ch) {
                    set.remove(&client_id);
                    if set.is_empty() {
                        chs.remove(&ch);
                    }
                }
            }
        }
    }
}

impl Drop for WsServerInner {
    fn drop(&mut self) {
        self.stop();
    }
}

async fn handle_ws_conn(
    server: Arc<WsServerInner>,
    stream: TcpStream,
    callback: Option<PfnWsEventCallback>,
) {
    let Ok(ws_stream) = tokio_tungstenite::accept_async(stream).await else {
        return;
    };

    let client_id = server.next_client_id.fetch_add(1, Ordering::Relaxed);
    let (tx, mut rx) = mpsc::unbounded_channel::<Message>();
    let tx_pong = tx.clone();
    {
        let mut clients = server.clients.write().unwrap_or_else(|e| e.into_inner());
        clients.insert(
            client_id,
            WsClientEntry {
                tx,
                channels: HashSet::new(),
                attrs: HashMap::new(),
            },
        );
    }

    if let Some(cb) = callback {
        let _ = tokio::task::spawn_blocking(move || {
            let empty = CString::new("").unwrap();
            let ptr = empty.as_ptr();
            cb(1, client_id, &ptr);
        })
        .await;
    }

    let (mut ws_sink, mut ws_read) = ws_stream.split();
    let writer_task = tokio::spawn(async move {
        while let Some(msg) = rx.recv().await {
            let is_close = matches!(msg, Message::Close(_));
            if ws_sink.send(msg).await.is_err() || is_close {
                break;
            }
        }
    });

    while let Some(item) = ws_read.next().await {
        let Ok(msg) = item else {
            break;
        };
        match msg {
            Message::Text(txt) => {
                if let Some(cb) = callback {
                    let s = txt.to_string();
                    let _ = tokio::task::spawn_blocking(move || {
                        let c = CString::new(s.replace('\0', "")).unwrap_or_default();
                        let ptr = c.as_ptr();
                        cb(2, client_id, &ptr);
                    })
                    .await;
                }
            }
            Message::Binary(bin) => {
                if let Some(cb) = callback {
                    let b64 = B64_STD.encode(&bin);
                    let _ = tokio::task::spawn_blocking(move || {
                        let c = CString::new(b64).unwrap_or_default();
                        let ptr = c.as_ptr();
                        cb(4, client_id, &ptr);
                    })
                    .await;
                }
            }
            Message::Ping(payload) => {
                let _ = tx_pong.send(Message::Pong(payload));
            }
            Message::Close(_) => break,
            _ => {}
        }
    }

    server.remove_client(client_id);
    writer_task.abort();

    if let Some(cb) = callback {
        let _ = tokio::task::spawn_blocking(move || {
            let empty = CString::new("").unwrap();
            let ptr = empty.as_ptr();
            cb(3, client_id, &ptr);
        })
        .await;
    }
}

/// RFC 6455 §1.3 Sec-WebSocket-Accept helper (retained for compatibility & unit tests).
pub fn compute_ws_accept(client_key: &str) -> String {
    let mut hasher = Sha1::new();
    hasher.update(client_key.trim().as_bytes());
    hasher.update(b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    B64_STD.encode(hasher.finalize())
}
