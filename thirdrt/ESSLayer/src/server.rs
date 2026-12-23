//! 基于 Tokio 异步协程的「保密服务器」实现（每服独立串行事件队列，避免阻塞 I/O 与回调重入死锁）。

use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};

use edk::abi::MDataInf;
use tokio::io::AsyncWriteExt;
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::mpsc;
use tokio::task::JoinHandle;

use crate::crypto::validate_rsa_pair;
use crate::protocol::{
    encode_msg_frame, read_wire_frame, server_handshake, server_pack_data, server_unpack_data,
    WireFrame, CLOSE_FRAME, MAX_FRAME_LEN,
};
use crate::runtime::{
    current_server_event, extract_handle_slot, invoke_server_callback, tokio_handle, ServerEvent,
};

enum OutboundCmd {
    Data(Vec<u8>),
    CloseGraceful,
}

struct ConnectedClient {
    peer_addr: String,
    tx: mpsc::UnboundedSender<OutboundCmd>,
    suppress_disconnect: AtomicBool,
    read_task: Mutex<Option<JoinHandle<()>>>,
    write_task: Mutex<Option<JoinHandle<()>>>,
}

impl ConnectedClient {
    fn shutdown(&self, suppress_event: bool) {
        if suppress_event {
            self.suppress_disconnect.store(true, Ordering::Release);
        }
        let _ = self.tx.send(OutboundCmd::CloseGraceful);
        if let Ok(mut g) = self.read_task.lock() {
            if let Some(h) = g.take() {
                h.abort();
            }
        }
        // writer 收到 CloseGraceful 后会尽力发 "CMG" 并自行退出
    }

    fn abort_all(&self) {
        self.suppress_disconnect.store(true, Ordering::Release);
        if let Ok(mut g) = self.read_task.lock() {
            if let Some(h) = g.take() {
                h.abort();
            }
        }
        if let Ok(mut g) = self.write_task.lock() {
            if let Some(h) = g.take() {
                h.abort();
            }
        }
    }
}

struct RunningSession {
    accept_task: JoinHandle<()>,
    event_tx: mpsc::UnboundedSender<ServerEvent>,
    clients: Arc<RwLock<HashMap<i32, Arc<ConnectedClient>>>>,
    /// 最近绑定端口（供测试/诊断使用）
    local_port: u16,
}

pub struct ServerObj {
    pub id: i32,
    running: AtomicBool,
    keys: Mutex<Option<(String, String)>>, // (priv_key_hex, modulus_hex)
    session: Mutex<Option<RunningSession>>,
    next_client_id: AtomicI32,
}

impl ServerObj {
    fn new(id: i32) -> Self {
        Self {
            id,
            running: AtomicBool::new(false),
            keys: Mutex::new(None),
            session: Mutex::new(None),
            next_client_id: AtomicI32::new(1),
        }
    }

    fn alloc_client_id(&self) -> i32 {
        loop {
            let v = self.next_client_id.fetch_add(1, Ordering::Relaxed);
            if v > 0 {
                return v;
            }
            let _ = self.next_client_id.compare_exchange(
                v.wrapping_add(1),
                1,
                Ordering::Relaxed,
                Ordering::Relaxed,
            );
        }
    }

    pub fn set_private_key(&self, priv_key: &str, modulus: &str) -> bool {
        if self.running.load(Ordering::Acquire) {
            return false;
        }
        if !validate_rsa_pair(priv_key, modulus) {
            return false;
        }
        if let Ok(mut g) = self.keys.lock() {
            *g = Some((priv_key.trim().to_string(), modulus.trim().to_string()));
            true
        } else {
            false
        }
    }

    pub fn start(&self, port: i32, callback: usize) -> bool {
        if self.running.load(Ordering::Acquire) {
            return false;
        }
        if !(0..=65535).contains(&port) {
            return false;
        }
        let (priv_key, modulus) = match self.keys.lock().ok().and_then(|g| g.clone()) {
            Some(pair) => pair,
            None => return false,
        };

        let rt = tokio_handle();
        let bind_res = rt.block_on(async { TcpListener::bind(("0.0.0.0", port as u16)).await });
        let listener = match bind_res {
            Ok(l) => l,
            Err(_) => return false,
        };
        let local_port = listener.local_addr().map(|a| a.port()).unwrap_or(port as u16);

        let clients: Arc<RwLock<HashMap<i32, Arc<ConnectedClient>>>> =
            Arc::new(RwLock::new(HashMap::new()));
        let (event_tx, mut event_rx) = mpsc::unbounded_channel::<ServerEvent>();

        // 专用串行回调分发协程（运行在 blocking 池，既保序又不阻塞异步 I/O）
        let server_id = self.id;
        rt.spawn_blocking(move || {
            while let Some(ev) = event_rx.blocking_recv() {
                invoke_server_callback(server_id, callback, ev);
            }
        });

        let accept_clients = Arc::clone(&clients);
        let accept_event_tx = event_tx.clone();
        let server_arc_id = self.id;
        let accept_task = rt.spawn(async move {
            loop {
                let (stream, peer) = match listener.accept().await {
                    Ok(pair) => pair,
                    Err(_) => break,
                };
                let _ = stream.set_nodelay(true);
                let peer_addr = format!("{}:{}", peer.ip(), peer.port());
                let priv_k = priv_key.clone();
                let mod_k = modulus.clone();
                let clients_ref = Arc::clone(&accept_clients);
                let ev_tx = accept_event_tx.clone();

                // 独立异步协程完成 RSA 握手与连接生命周期管理
                tokio::spawn(async move {
                    handle_accepted_client(
                        server_arc_id,
                        stream,
                        peer_addr,
                        priv_k,
                        mod_k,
                        clients_ref,
                        ev_tx,
                    )
                    .await;
                });
            }
        });

        let mut sess_guard = match self.session.lock() {
            Ok(g) => g,
            Err(_) => {
                accept_task.abort();
                return false;
            }
        };
        *sess_guard = Some(RunningSession {
            accept_task,
            event_tx,
            clients,
            local_port,
        });
        self.running.store(true, Ordering::Release);
        true
    }

    pub fn stop(&self) {
        if !self.running.swap(false, Ordering::AcqRel) {
            return;
        }
        let session = self.session.lock().ok().and_then(|mut g| g.take());
        if let Some(sess) = session {
            sess.accept_task.abort();
            let all_clients: Vec<Arc<ConnectedClient>> = sess
                .clients
                .write()
                .ok()
                .map(|mut m| m.drain().map(|(_, v)| v).collect())
                .unwrap_or_default();
            for cli in all_clients {
                cli.abort_all();
            }
            drop(sess.event_tx);
        }
    }

    pub fn local_port(&self) -> u16 {
        self.session
            .lock()
            .ok()
            .and_then(|g| g.as_ref().map(|s| s.local_port))
            .unwrap_or(0)
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn send_data(&self, client_handle: i32, payload: Vec<u8>) -> bool {
        if !self.running.load(Ordering::Acquire) || payload.is_empty() {
            return false;
        }
        let client = self
            .session
            .lock()
            .ok()
            .and_then(|g| {
                g.as_ref().and_then(|s| {
                    s.clients
                        .read()
                        .ok()
                        .and_then(|m| m.get(&client_handle).cloned())
                })
            });
        match client {
            Some(c) => c.tx.send(OutboundCmd::Data(payload)).is_ok(),
            None => false,
        }
    }

    pub fn close_client(&self, client_handle: i32) -> bool {
        if !self.running.load(Ordering::Acquire) {
            return false;
        }
        let removed = self.session.lock().ok().and_then(|g| {
            g.as_ref()
                .and_then(|s| s.clients.write().ok().and_then(|mut m| m.remove(&client_handle)))
        });
        if let Some(c) = removed {
            c.shutdown(true);
            true
        } else {
            false
        }
    }

    pub fn get_msg_code(&self) -> i32 {
        if !self.running.load(Ordering::Acquire) {
            return -1;
        }
        current_server_event(self.id)
            .map(|e| e.msg_code)
            .unwrap_or(-1)
    }

    pub fn get_client_handle(&self) -> i32 {
        if !self.running.load(Ordering::Acquire) {
            return -1;
        }
        current_server_event(self.id)
            .map(|e| e.client_handle)
            .unwrap_or(-1)
    }

    pub fn get_client_ip(&self, client_handle: i32) -> String {
        if !self.running.load(Ordering::Acquire) {
            return String::new();
        }
        if let Some(ip) = self.session.lock().ok().and_then(|g| {
            g.as_ref().and_then(|s| {
                s.clients
                    .read()
                    .ok()
                    .and_then(|m| m.get(&client_handle).map(|c| c.peer_addr.clone()))
            })
        }) {
            return ip;
        }
        // 对齐原版说明：断开回调期间客户端已从在线表移除，但仍可取回其断开前 IP:端口
        if let Some(ev) = current_server_event(self.id) {
            if ev.client_handle == client_handle {
                return ev.peer_addr.clone();
            }
        }
        String::new()
    }

    pub fn get_msg_data(&self) -> Option<Vec<u8>> {
        if !self.running.load(Ordering::Acquire) {
            return None;
        }
        let ev = current_server_event(self.id)?;
        if ev.msg_code == 3 {
            Some(ev.payload.clone())
        } else {
            None
        }
    }
}

async fn handle_accepted_client(
    server_id: i32,
    mut stream: TcpStream,
    peer_addr: String,
    priv_key: String,
    modulus: String,
    clients: Arc<RwLock<HashMap<i32, Arc<ConnectedClient>>>>,
    event_tx: mpsc::UnboundedSender<ServerEvent>,
) {
    let (session_key, style) = match server_handshake(&mut stream, &priv_key, &modulus).await {
        Ok(res) => res,
        Err(_) => {
            let _ = stream.shutdown().await;
            return;
        }
    };

    let Some(srv) = lookup_server(server_id) else {
        let _ = stream.shutdown().await;
        return;
    };
    if !srv.is_running() {
        let _ = stream.shutdown().await;
        return;
    }

    let client_handle = srv.alloc_client_id();
    let (mut rd, mut wr) = stream.into_split();
    let (tx, mut rx) = mpsc::unbounded_channel::<OutboundCmd>();

    let conn = Arc::new(ConnectedClient {
        peer_addr: peer_addr.clone(),
        tx,
        suppress_disconnect: AtomicBool::new(false),
        read_task: Mutex::new(None),
        write_task: Mutex::new(None),
    });

    // 异步写协程：加密 S -> C 帧（[md5:32][data]）并发送
    let wr_key = session_key.clone();
    let wr_task = tokio::spawn(async move {
        while let Some(cmd) = rx.recv().await {
            match cmd {
                OutboundCmd::Data(payload) => {
                    let cipher = server_pack_data(&payload, &wr_key, style);
                    let frame = encode_msg_frame(&cipher);
                    if wr.write_all(&frame).await.is_err() || wr.flush().await.is_err() {
                        break;
                    }
                }
                OutboundCmd::CloseGraceful => {
                    let _ = wr.write_all(CLOSE_FRAME).await;
                    let _ = wr.flush().await;
                    let _ = wr.shutdown().await;
                    break;
                }
            }
        }
    });
    if let Ok(mut g) = conn.write_task.lock() {
        *g = Some(wr_task);
    }

    // 先入队「新客户连接」(msg_code = 1) 再启动读协程，保证到达早于数据/断开事件。
    if let Ok(mut m) = clients.write() {
        if !srv.is_running() {
            conn.abort_all();
            return;
        }
        m.insert(client_handle, Arc::clone(&conn));
    }
    let _ = event_tx.send(ServerEvent {
        msg_code: 1,
        client_handle,
        peer_addr: peer_addr.clone(),
        payload: Vec::new(),
    });

    // 异步读协程：解帧 + 校验 C -> S 序号与 MD5 + 投递事件
    if let Ok(mut g) = conn.read_task.lock() {
        if !conn.suppress_disconnect.load(Ordering::Acquire) && srv.is_running() {
            let rd_conn = Arc::clone(&conn);
            let rd_clients = Arc::clone(&clients);
            let rd_event_tx = event_tx.clone();
            let rd_peer = peer_addr;
            let rd_task = tokio::spawn(async move {
                let mut last_seq = 0i32;
                loop {
                    match read_wire_frame(&mut rd, MAX_FRAME_LEN).await {
                        Ok(WireFrame::Msg(cipher)) => {
                            if let Some(plain) =
                                server_unpack_data(&cipher, &mut last_seq, &session_key, style)
                            {
                                let _ = rd_event_tx.send(ServerEvent {
                                    msg_code: 3,
                                    client_handle,
                                    peer_addr: rd_peer.clone(),
                                    payload: plain,
                                });
                            }
                        }
                        Ok(WireFrame::Close) | Ok(WireFrame::Eof) | Err(_) => break,
                    }
                }

                // 从在线表移除，并按需发送断开事件（msg_code = 2）
                if let Ok(mut m) = rd_clients.write() {
                    m.remove(&client_handle);
                }
                let _ = rd_conn.tx.send(OutboundCmd::CloseGraceful);
                if !rd_conn.suppress_disconnect.swap(true, Ordering::AcqRel) {
                    let _ = rd_event_tx.send(ServerEvent {
                        msg_code: 2,
                        client_handle,
                        peer_addr: rd_peer,
                        payload: Vec::new(),
                    });
                }
            });
            *g = Some(rd_task);
        }
    };
}

// ============================================================================
// 全局服务器句柄注册表（32 位不透明 ID -> Arc<ServerObj>）
// ============================================================================

static NEXT_SERVER_ID: AtomicI32 = AtomicI32::new(1);
static SERVERS: OnceLock<RwLock<HashMap<i32, Arc<ServerObj>>>> = OnceLock::new();

fn server_map() -> &'static RwLock<HashMap<i32, Arc<ServerObj>>> {
    SERVERS.get_or_init(|| RwLock::new(HashMap::new()))
}

fn alloc_server_id() -> i32 {
    loop {
        let id = NEXT_SERVER_ID.fetch_add(1, Ordering::Relaxed);
        if id > 0 {
            return id;
        }
        let _ = NEXT_SERVER_ID.compare_exchange(
            id.wrapping_add(1),
            1,
            Ordering::Relaxed,
            Ordering::Relaxed,
        );
    }
}

pub fn create_server_obj() -> Arc<ServerObj> {
    let id = alloc_server_id();
    let obj = Arc::new(ServerObj::new(id));
    if let Ok(mut m) = server_map().write() {
        m.insert(id, Arc::clone(&obj));
    }
    obj
}

pub fn lookup_server(id: i32) -> Option<Arc<ServerObj>> {
    if id <= 0 {
        return None;
    }
    server_map().read().ok().and_then(|m| m.get(&id).cloned())
}

pub fn remove_server(id: i32) {
    if id <= 0 {
        return;
    }
    if let Some(obj) = server_map().write().ok().and_then(|mut m| m.remove(&id)) {
        obj.stop();
    }
}

pub unsafe fn init_server_slot(args: &[MDataInf]) {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return;
    }
    let obj = create_server_obj();
    ptr::write_unaligned(slot, obj.id);
}

pub unsafe fn borrow_server_or_init(args: &[MDataInf]) -> Option<Arc<ServerObj>> {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return None;
    }
    let id = ptr::read_unaligned(slot);
    if let Some(existing) = lookup_server(id) {
        return Some(existing);
    }
    let obj = create_server_obj();
    ptr::write_unaligned(slot, obj.id);
    Some(obj)
}

pub unsafe fn borrow_server(args: &[MDataInf]) -> Option<Arc<ServerObj>> {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return None;
    }
    lookup_server(ptr::read_unaligned(slot))
}

pub unsafe fn release_server_slot(args: &[MDataInf]) {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return;
    }
    let id = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, 0);
    remove_server(id);
}
