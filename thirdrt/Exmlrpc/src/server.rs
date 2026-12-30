//! 基于 Tokio 的跨平台高性能远程服务端（自动同时支持 ERPC 2.0 与原版 ERPC 1.0 客户端）。

use core::ffi::c_void;
use core::ptr;
use std::collections::{HashMap, HashSet};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

use edk::abi::MDataInf;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::TcpListener;
use tokio::sync::{mpsc, Notify, Semaphore};
use tokio_rustls::TlsAcceptor;

use crate::protocol::*;
use crate::runtime::{
    extract_obj_slot, invoke_server_callback, tokio_handle, ServerDelivery,
};

const OUTBOUND_QUEUE_CAP: usize = 512;

struct ClientConn {
    handle: i32,
    peer_ip: String,
    proto: AtomicU8, // 0=未识别, 1=ERPC 1.0, 2=ERPC 2.0
    frag_size: AtomicU32,
    tx: mpsc::Sender<Vec<u8>>,
    close_notify: Arc<Notify>,
    cancelled: Mutex<HashSet<String>>,
    v1_push_seq: AtomicU64,
    v2_push_seq: AtomicU64,
}

impl ClientConn {
    fn mark_cancelled(&self, msg_id: &str) {
        if let Ok(mut set) = self.cancelled.lock() {
            if set.len() > 4096 {
                set.clear();
            }
            set.insert(msg_id.to_owned());
        }
    }

    fn take_cancelled(&self, msg_id: &str) -> bool {
        self.cancelled
            .lock()
            .map(|mut set| set.remove(msg_id))
            .unwrap_or(false)
    }

    fn try_send_wire(&self, wire: Vec<u8>) -> bool {
        self.tx.try_send(wire).is_ok()
    }
}

struct ServerShared {
    running: AtomicBool,
    callback_addr: AtomicU64,
    serial_mode: AtomicBool,
    min_threads: AtomicU32,
    max_threads: AtomicU32,
    timeout_ms: AtomicU32,
    next_client_id: AtomicI32,
    clients: RwLock<HashMap<i32, Arc<ClientConn>>>,
    stop_notify: Arc<Notify>,
    callback_sem: RwLock<Arc<Semaphore>>,
}

impl ServerShared {
    fn new() -> Self {
        Self {
            running: AtomicBool::new(false),
            callback_addr: AtomicU64::new(0),
            serial_mode: AtomicBool::new(true),
            min_threads: AtomicU32::new(4),
            max_threads: AtomicU32::new(20),
            timeout_ms: AtomicU32::new(30_000),
            next_client_id: AtomicI32::new(1),
            clients: RwLock::new(HashMap::new()),
            stop_notify: Arc::new(Notify::new()),
            callback_sem: RwLock::new(Arc::new(Semaphore::new(1))),
        }
    }

    fn alloc_client_handle(&self) -> i32 {
        loop {
            let h = self.next_client_id.fetch_add(1, Ordering::Relaxed);
            if h > 0 {
                return h;
            }
            let _ = self.next_client_id.compare_exchange(
                h.wrapping_add(1),
                1,
                Ordering::Relaxed,
                Ordering::Relaxed,
            );
        }
    }

    fn current_sem(&self) -> Arc<Semaphore> {
        self.callback_sem
            .read()
            .map(|g| Arc::clone(&*g))
            .unwrap_or_else(|_| Arc::new(Semaphore::new(1)))
    }

    fn refresh_sem(&self) {
        let permits = if self.serial_mode.load(Ordering::Acquire) {
            1usize
        } else {
            self.max_threads.load(Ordering::Acquire).clamp(1, 512) as usize
        };
        if let Ok(mut g) = self.callback_sem.write() {
            *g = Arc::new(Semaphore::new(permits));
        }
    }
}

pub struct ErpcServer {
    shared: Arc<ServerShared>,
    bound_addr: Mutex<Option<SocketAddr>>,
    accept_task: Mutex<Option<tokio::task::JoinHandle<()>>>,
}

impl ErpcServer {
    pub fn new() -> Self {
        Self {
            shared: Arc::new(ServerShared::new()),
            bound_addr: Mutex::new(None),
            accept_task: Mutex::new(None),
        }
    }

    pub fn set_pool_thread_num(&self, min_threads: i32, max_threads: i32) -> bool {
        if min_threads < 1 || max_threads < min_threads {
            return false;
        }
        self.shared.min_threads.store(min_threads as u32, Ordering::Release);
        self.shared.max_threads.store(max_threads as u32, Ordering::Release);
        self.shared.refresh_sem();
        true
    }

    pub fn set_timeout_ms(&self, timeout_ms: i32) -> bool {
        if timeout_ms < 0 {
            return false;
        }
        let v = if timeout_ms == 0 { 30_000 } else { timeout_ms as u32 };
        self.shared.timeout_ms.store(v, Ordering::Release);
        true
    }

    pub fn start(&self, port: i32, callback_addr: usize, serial: bool) -> bool {
        self.start_inner(port, callback_addr, serial, "0.0.0.0", None)
    }

    pub fn start_tls(
        &self,
        port: i32,
        cert_path: &str,
        key_path: &str,
        client_ca_path: Option<&str>,
        callback_addr: usize,
        listen_host: &str,
    ) -> bool {
        if !(0..=65535).contains(&port) {
            return false;
        }
        let Ok(acceptor) = crate::tls::build_server_tls_acceptor(cert_path, key_path, client_ca_path)
        else {
            return false;
        };
        self.start_inner(port, callback_addr, callback_addr != 0, listen_host, Some(acceptor))
    }

    fn start_inner(
        &self,
        port: i32,
        callback_addr: usize,
        serial: bool,
        listen_host: &str,
        tls_acceptor: Option<TlsAcceptor>,
    ) -> bool {
        if !(0..=65535).contains(&port) {
            return false;
        }
        if self.shared.running.load(Ordering::Acquire) {
            self.stop();
        }
        self.shared.callback_addr.store(callback_addr as u64, Ordering::Release);
        self.shared.serial_mode.store(serial, Ordering::Release);
        self.shared.refresh_sem();

        let host_trimmed = listen_host.trim();
        let bind_addr = if host_trimmed.is_empty() {
            format!("0.0.0.0:{port}")
        } else if host_trimmed.contains(':') && !host_trimmed.starts_with('[') {
            format!("[{host_trimmed}]:{port}")
        } else {
            format!("{host_trimmed}:{port}")
        };
        let rt = tokio_handle();
        let listener = match rt.block_on(TcpListener::bind(&bind_addr)) {
            Ok(l) => l,
            Err(_) => return false,
        };
        if let Ok(local) = listener.local_addr() {
            if let Ok(mut g) = self.bound_addr.lock() {
                *g = Some(local);
            }
        }
        self.shared.running.store(true, Ordering::Release);

        let shared = Arc::clone(&self.shared);
        let task = rt.spawn(async move {
            accept_loop(listener, shared, tls_acceptor).await;
        });
        if let Ok(mut g) = self.accept_task.lock() {
            *g = Some(task);
        }
        true
    }

    pub fn bound_port(&self) -> u16 {
        self.bound_addr
            .lock()
            .ok()
            .and_then(|g| g.map(|a| a.port()))
            .unwrap_or(0)
    }

    pub fn stop(&self) {
        if !self.shared.running.swap(false, Ordering::AcqRel) {
            return;
        }
        self.shared.stop_notify.notify_waiters();

        // 向所有在线客户端发送优雅下线通知并断开
        let snapshot: Vec<Arc<ClientConn>> = self
            .shared
            .clients
            .write()
            .map(|mut m| m.drain().map(|(_, v)| v).collect())
            .unwrap_or_default();
        for cli in snapshot {
            let proto = cli.proto.load(Ordering::Acquire);
            if proto == VERSION_V1 {
                let _ = cli.try_send_wire(encode_v1_close());
            } else {
                let body = encode_ctrl_goaway(1000, "server stopping");
                let id = format_msg_id_v2(cli.v2_push_seq.fetch_add(1, Ordering::Relaxed));
                let _ = cli.try_send_wire(encode_v2_control(&id, ControlCode::GoAway, &body));
                let cbody = encode_ctrl_close("server stopping");
                let id2 = format_msg_id_v2(cli.v2_push_seq.fetch_add(1, Ordering::Relaxed));
                let _ = cli.try_send_wire(encode_v2_control(&id2, ControlCode::Close, &cbody));
            }
            cli.close_notify.notify_waiters();
        }

        if let Ok(mut g) = self.accept_task.lock() {
            if let Some(h) = g.take() {
                h.abort();
            }
        }
        if let Ok(mut g) = self.bound_addr.lock() {
            *g = None;
        }
    }

    pub fn send_to_request_code(&self, req_code: &str, payload: &[u8]) -> bool {
        let Some((h_str, msg_id)) = req_code.split_once(':') else {
            return false;
        };
        let Ok(handle) = h_str.parse::<i32>() else {
            return false;
        };
        let Some(cli) = self
            .shared
            .clients
            .read()
            .ok()
            .and_then(|m| m.get(&handle).cloned())
        else {
            return false;
        };
        send_reply_to_conn(&cli, msg_id, payload)
    }

    pub fn send_to_client_handle(&self, handle: i32, payload: &[u8]) -> bool {
        let Some(cli) = self
            .shared
            .clients
            .read()
            .ok()
            .and_then(|m| m.get(&handle).cloned())
        else {
            return false;
        };
        let frag = cli.frag_size.load(Ordering::Acquire) as usize;
        let proto = cli.proto.load(Ordering::Acquire);
        let wire = if proto == VERSION_V1 {
            let msg_id = format_msg_id_v1(cli.v1_push_seq.fetch_add(1, Ordering::Relaxed));
            match encode_v1_message(&msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return false,
            }
        } else {
            let msg_id = format_msg_id_v2(cli.v2_push_seq.fetch_add(1, Ordering::Relaxed));
            match encode_v2_message(MsgType::Event, 0, &msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return false,
            }
        };
        cli.try_send_wire(wire)
    }

    pub fn broadcast(&self, payload: &[u8], exclude_handle: i32) -> i32 {
        let handles = self.get_all_clients();
        let mut sent = 0i32;
        for h in handles {
            if exclude_handle > 0 && h == exclude_handle {
                continue;
            }
            if self.send_to_client_handle(h, payload) {
                sent += 1;
            }
        }
        sent
    }

    pub fn get_client_ip(&self, handle: i32) -> Option<String> {
        self.shared
            .clients
            .read()
            .ok()
            .and_then(|m| m.get(&handle).map(|c| c.peer_ip.clone()))
    }

    pub fn get_client_protocol_version(&self, handle: i32) -> i32 {
        self.shared
            .clients
            .read()
            .ok()
            .and_then(|m| m.get(&handle).map(|c| c.proto.load(Ordering::Acquire) as i32))
            .unwrap_or(0)
    }

    pub fn get_client_count(&self) -> i32 {
        if !self.shared.running.load(Ordering::Acquire) {
            return 0;
        }
        self.shared
            .clients
            .read()
            .map(|m| m.len() as i32)
            .unwrap_or(-1)
    }

    pub fn get_all_clients(&self) -> Vec<i32> {
        let mut list: Vec<i32> = self
            .shared
            .clients
            .read()
            .map(|m| m.keys().copied().collect())
            .unwrap_or_default();
        list.sort_unstable();
        list
    }

    pub fn disconnect_client(&self, handle: i32) -> bool {
        let cli = self
            .shared
            .clients
            .write()
            .ok()
            .and_then(|mut m| m.remove(&handle));
        let Some(cli) = cli else {
            return false;
        };
        let proto = cli.proto.load(Ordering::Acquire);
        if proto == VERSION_V1 {
            let _ = cli.try_send_wire(encode_v1_close());
        } else {
            let body = encode_ctrl_close("disconnected by server");
            let id = format_msg_id_v2(cli.v2_push_seq.fetch_add(1, Ordering::Relaxed));
            let _ = cli.try_send_wire(encode_v2_control(&id, ControlCode::Close, &body));
        }
        cli.close_notify.notify_waiters();
        true
    }
}

impl Drop for ErpcServer {
    fn drop(&mut self) {
        self.stop();
    }
}

// ============================================================================
// 对象实例绑定到 SDT_INT_PTR 隐藏槽位
// ============================================================================

pub fn ctor_server(args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        return;
    };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let srv = Box::new(ErpcServer::new());
        *slot = Box::into_raw(srv) as *mut c_void;
    }
}

pub fn dtor_server(args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        return;
    };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let raw = *slot as *mut ErpcServer;
        if !raw.is_null() {
            *slot = ptr::null_mut();
            let srv = Box::from_raw(raw);
            srv.stop();
            drop(srv);
        }
    }
}

pub unsafe fn borrow_server_or_init<'a>(args: &[MDataInf]) -> Option<&'a ErpcServer> {
    let a0 = args.first()?;
    let slot = extract_obj_slot(a0);
    if slot.is_null() {
        return None;
    }
    if (*slot).is_null() {
        let srv = Box::new(ErpcServer::new());
        *slot = Box::into_raw(srv) as *mut c_void;
    }
    Some(&*(*slot as *const ErpcServer))
}

// ============================================================================
// Tokio Accept Loop & Per-Connection Dual-Protocol Session
// ============================================================================

fn register_accepted_client(
    shared: &Arc<ServerShared>,
    peer_ip: String,
) -> (Arc<ClientConn>, mpsc::Receiver<Vec<u8>>) {
    let handle = shared.alloc_client_handle();
    let (tx, rx) = mpsc::channel::<Vec<u8>>(OUTBOUND_QUEUE_CAP);
    let conn = Arc::new(ClientConn {
        handle,
        peer_ip,
        proto: AtomicU8::new(0),
        frag_size: AtomicU32::new(DEFAULT_FRAGMENT_SIZE as u32),
        tx,
        close_notify: Arc::new(Notify::new()),
        cancelled: Mutex::new(HashSet::new()),
        v1_push_seq: AtomicU64::new(0),
        v2_push_seq: AtomicU64::new(0),
    });
    if let Ok(mut map) = shared.clients.write() {
        map.insert(handle, Arc::clone(&conn));
    }

    // 通知业务层：新客户连接成功（msg_kind = 0）
    dispatch_server_lifecycle(shared, &conn, 0);
    (conn, rx)
}

async fn accept_loop(
    listener: TcpListener,
    shared: Arc<ServerShared>,
    tls_acceptor: Option<TlsAcceptor>,
) {
    loop {
        let accepted = tokio::select! {
            _ = shared.stop_notify.notified() => break,
            res = listener.accept() => res,
        };
        let Ok((stream, peer_addr)) = accepted else {
            if !shared.running.load(Ordering::Acquire) {
                break;
            }
            tokio::time::sleep(Duration::from_millis(10)).await;
            continue;
        };
        let _ = stream.set_nodelay(true);
        let shared_c = Arc::clone(&shared);
        let peer_ip = peer_addr.ip().to_string();

        if let Some(acceptor) = tls_acceptor.clone() {
            tokio::spawn(async move {
                let hs_ms = shared_c.timeout_ms.load(Ordering::Acquire).clamp(3_000, 60_000);
                let tls_res = tokio::select! {
                    _ = shared_c.stop_notify.notified() => return,
                    res = tokio::time::timeout(
                        Duration::from_millis(hs_ms as u64),
                        acceptor.accept(stream),
                    ) => res,
                };
                let Ok(Ok(tls_stream)) = tls_res else {
                    // TLS / mTLS 握手失败或客户端证书校验未通过：直接断开，不注册客户也不触发上线事件
                    return;
                };
                if !shared_c.running.load(Ordering::Acquire) {
                    return;
                }
                let (conn, rx) = register_accepted_client(&shared_c, peer_ip);
                let (reader, writer) = tokio::io::split(tls_stream);
                run_client_session(reader, writer, conn, rx, shared_c).await;
            });
        } else {
            let (conn, rx) = register_accepted_client(&shared_c, peer_ip);
            let (reader, writer) = stream.into_split();
            tokio::spawn(async move {
                run_client_session(reader, writer, conn, rx, shared_c).await;
            });
        }
    }
}

fn send_reply_to_conn(cli: &ClientConn, msg_id: &str, payload: &[u8]) -> bool {
    if cli.take_cancelled(msg_id) {
        // 客户端已发送 CANCEL，静默丢弃响应，不报错
        return true;
    }
    let frag = cli.frag_size.load(Ordering::Acquire) as usize;
    let proto = cli.proto.load(Ordering::Acquire);
    let wire = if proto == VERSION_V1 || msg_id.len() == 4 {
        match encode_v1_message(msg_id, payload, frag) {
            Ok(w) => w,
            Err(_) => return false,
        }
    } else {
        match encode_v2_message(MsgType::Response, 0, msg_id, payload, frag) {
            Ok(w) => w,
            Err(_) => return false,
        }
    };
    cli.try_send_wire(wire)
}

fn dispatch_server_lifecycle(shared: &Arc<ServerShared>, conn: &Arc<ClientConn>, msg_kind: i32) {
    let cb = shared.callback_addr.load(Ordering::Acquire) as usize;
    let handle = conn.handle;
    let peer_ip = conn.peer_ip.clone();
    let proto = conn.proto.load(Ordering::Acquire) as i32;
    if cb != 0 {
        let sem = shared.current_sem();
        tokio::spawn(async move {
            let Ok(_permit) = sem.acquire_owned().await else {
                return;
            };
            let delivery = ServerDelivery {
                msg_kind,
                client_handle: handle,
                req_code: String::new(),
                payload: Vec::new(),
            };
            let _ = tokio::task::spawn_blocking(move || {
                invoke_server_callback(cb, delivery);
            })
            .await;
        });
    }
    if !crate::rpc_dispatch::matching_events(msg_kind).is_empty() {
        tokio::spawn(async move {
            let _ = crate::rpc_dispatch::dispatch_rpc_events(
                msg_kind,
                handle,
                peer_ip,
                proto,
                String::new(),
                Vec::new(),
            )
            .await;
        });
    }
}

fn dispatch_server_request(
    shared: &Arc<ServerShared>,
    conn: &Arc<ClientConn>,
    msg_id: String,
    payload: Vec<u8>,
) {
    let cb = shared.callback_addr.load(Ordering::Acquire) as usize;
    let handle = conn.handle;
    let proto = conn.proto.load(Ordering::Acquire) as i32;

    // Fast-path: execute middleware-free `@异步` `@eRPC方法` inline on reader task (zero tokio::spawn when already done)
    match crate::rpc_dispatch::try_dispatch_rpc_fast(
        handle,
        &conn.peer_ip,
        proto,
        &msg_id,
        &payload,
    ) {
        crate::rpc_dispatch::FastRpcDispatch::Done(reply) => {
            let _ = send_reply_to_conn(conn, &msg_id, &reply);
            return;
        }
        crate::rpc_dispatch::FastRpcDispatch::Pending { tid, ctx, ctx_id } => {
            let conn_c = Arc::clone(conn);
            tokio::spawn(async move {
                let reply = crate::rpc_dispatch::finish_pending_rpc_fast(tid, ctx, ctx_id).await;
                let _ = send_reply_to_conn(&conn_c, &msg_id, &reply);
            });
            return;
        }
        crate::rpc_dispatch::FastRpcDispatch::Fallback => {}
    }

    let peer_ip = conn.peer_ip.clone();
    let req_code = format!("{handle}:{msg_id}");
    let conn_c = Arc::clone(conn);
    let sem = shared.current_sem();
    let use_serial = shared.serial_mode.load(Ordering::Acquire);

    tokio::spawn(async move {
        // 1. 优先尝试声明式 @eRPC方法（JSON-RPC 信封）
        if let Some(reply) = crate::rpc_dispatch::try_dispatch_rpc_method(
            handle,
            peer_ip.clone(),
            proto,
            req_code.clone(),
            &payload,
            cb != 0,
        )
        .await
        {
            let _ = send_reply_to_conn(&conn_c, &msg_id, &reply);
            return;
        }

        // 2. 传统回调函数模式
        if cb != 0 {
            let _permit = if use_serial {
                sem.acquire_owned().await.ok()
            } else {
                sem.acquire_owned().await.ok()
            };
            let delivery = ServerDelivery {
                msg_kind: 2,
                client_handle: handle,
                req_code,
                payload,
            };
            let _ = tokio::task::spawn_blocking(move || {
                invoke_server_callback(cb, delivery);
            })
            .await;
            return;
        }

        // 3. 声明式 @eRPC事件 消息（处理非 JSON-RPC 原始文本/字节集请求，有返回值则自动回发）
        if let Some(reply) = crate::rpc_dispatch::dispatch_rpc_events(
            2,
            handle,
            peer_ip,
            proto,
            req_code,
            payload,
        )
        .await
        {
            let _ = send_reply_to_conn(&conn_c, &msg_id, &reply);
        }
    });
}

async fn run_client_session<R, W>(
    mut reader: R,
    mut writer: W,
    conn: Arc<ClientConn>,
    mut rx: mpsc::Receiver<Vec<u8>>,
    shared: Arc<ServerShared>,
) where
    R: AsyncRead + Unpin + Send + 'static,
    W: AsyncWrite + Unpin + Send + 'static,
{
    let write_close = Arc::clone(&conn.close_notify);
    let stop_w = Arc::clone(&shared.stop_notify);

    let write_task = tokio::spawn(async move {
        loop {
            tokio::select! {
                _ = write_close.notified() => {
                    while let Ok(pkt) = rx.try_recv() {
                        let _ = writer.write_all(&pkt).await;
                    }
                    let _ = writer.shutdown().await;
                    break;
                }
                _ = stop_w.notified() => {
                    while let Ok(pkt) = rx.try_recv() {
                        let _ = writer.write_all(&pkt).await;
                    }
                    let _ = writer.shutdown().await;
                    break;
                }
                maybe = rx.recv() => {
                    match maybe {
                        Some(pkt) => {
                            if writer.write_all(&pkt).await.is_err() {
                                break;
                            }
                        }
                        None => break,
                    }
                }
            }
        }
    });

    // 服务端开启 allow_v1 = true，按首帧 Magic 自动同时兼容 ERPC 2.0 与原版 ERPC 1.0 客户端
    let mut parser = StreamParser::new(true);
    let mut read_buf = vec![0u8; 16 * 1024];
    let mut events = Vec::new();
    let mut last_expire = Instant::now();
    let mut ctrl_seq = 1u64;

    loop {
        let n = tokio::select! {
            _ = conn.close_notify.notified() => break,
            _ = shared.stop_notify.notified() => break,
            res = reader.read(&mut read_buf) => {
                match res {
                    Ok(0) => break,
                    Ok(n) => n,
                    Err(_) => break,
                }
            }
        };

        events.clear();
        parser.feed(&read_buf[..n], &mut events);
        if last_expire.elapsed() >= Duration::from_secs(5) {
            parser.expire_stale(&mut events);
            last_expire = Instant::now();
        }
        if let Some(ver) = parser.detected_version() {
            conn.proto.store(ver, Ordering::Release);
        }

        let mut should_close = false;
        for ev in events.drain(..) {
            match ev {
                ParseEvent::ProtocolError { code, reason, fatal } => {
                    if conn.proto.load(Ordering::Acquire) != VERSION_V1 {
                        let body = encode_ctrl_protocol_error(code, &reason);
                        let id = format_msg_id_v2(ctrl_seq);
                        ctrl_seq += 1;
                        let _ = conn.try_send_wire(encode_v2_control(&id, ControlCode::ProtocolError, &body));
                    }
                    if fatal {
                        should_close = true;
                        break;
                    }
                }
                ParseEvent::Message(msg) => {
                    if msg.version == VERSION_V1 {
                        if msg.msg_type == MsgType::Control {
                            if msg.msg_id == "0000" {
                                should_close = true;
                                break;
                            } else if msg.msg_id == "0001" && msg.payload.len() == 4 {
                                if let Ok(cancel_id) = std::str::from_utf8(&msg.payload) {
                                    conn.mark_cancelled(cancel_id);
                                }
                            }
                            continue;
                        }
                        dispatch_server_request(&shared, &conn, msg.msg_id, msg.payload);
                        continue;
                    }

                    // ERPC 2.0 消息处理
                    if (msg.flags & FLAG_ACK_REQUIRED) != 0 && msg.msg_type != MsgType::Control {
                        let ack_body = encode_ctrl_ack(&msg.msg_id, AckStatus::Ok);
                        let id = format_msg_id_v2(ctrl_seq);
                        ctrl_seq += 1;
                        let _ = conn.try_send_wire(encode_v2_control(&id, ControlCode::Ack, &ack_body));
                    }

                    match msg.msg_type {
                        MsgType::Control => {
                            if msg.payload.len() < 2 {
                                continue;
                            }
                            let code_raw = u16::from_le_bytes([msg.payload[0], msg.payload[1]]);
                            let body = &msg.payload[2..];
                            match ControlCode::from_u16(code_raw) {
                                Some(ControlCode::Hello) => {
                                    if let Some(vers) = decode_ctrl_hello(body) {
                                        let chosen = if vers.contains(&VERSION_V2) {
                                            VERSION_V2
                                        } else {
                                            0
                                        };
                                        if chosen == VERSION_V2 {
                                            let reply = encode_ctrl_hello(&[VERSION_V2]);
                                            let id = format_msg_id_v2(ctrl_seq);
                                            ctrl_seq += 1;
                                            let _ = conn.try_send_wire(encode_v2_control(
                                                &id,
                                                ControlCode::Hello,
                                                &reply,
                                            ));
                                        } else {
                                            let err = encode_ctrl_protocol_error(
                                                ProtocolErrorCode::UnsupportedVersion,
                                                "only ERPC v2 supported on ERPC magic",
                                            );
                                            let id = format_msg_id_v2(ctrl_seq);
                                            ctrl_seq += 1;
                                            let _ = conn.try_send_wire(encode_v2_control(
                                                &id,
                                                ControlCode::ProtocolError,
                                                &err,
                                            ));
                                            should_close = true;
                                            break;
                                        }
                                    }
                                }
                                Some(ControlCode::Ping) => {
                                    if body.len() == 8 {
                                        let id = format_msg_id_v2(ctrl_seq);
                                        ctrl_seq += 1;
                                        let _ = conn.try_send_wire(encode_v2_control(
                                            &id,
                                            ControlCode::Pong,
                                            body,
                                        ));
                                    }
                                }
                                Some(ControlCode::Settings) => {
                                    if let Some(peer_s) = decode_ctrl_settings(body) {
                                        let negotiated = ConnSettings::default().merge_peer(&peer_s);
                                        parser.apply_settings(&negotiated);
                                        conn.frag_size.store(
                                            negotiated.max_fragment_size.min(DEFAULT_FRAGMENT_SIZE as u32),
                                            Ordering::Release,
                                        );
                                        let reply = encode_ctrl_settings(&negotiated);
                                        let id = format_msg_id_v2(ctrl_seq);
                                        ctrl_seq += 1;
                                        let _ = conn.try_send_wire(encode_v2_control(
                                            &id,
                                            ControlCode::Settings,
                                            &reply,
                                        ));
                                    }
                                }
                                Some(ControlCode::Cancel) => {
                                    if body.len() == 8 {
                                        if let Ok(cid) = std::str::from_utf8(body) {
                                            conn.mark_cancelled(cid);
                                        }
                                    }
                                }
                                Some(ControlCode::Close) | Some(ControlCode::GoAway) => {
                                    should_close = true;
                                    break;
                                }
                                Some(ControlCode::Pong)
                                | Some(ControlCode::Ack)
                                | Some(ControlCode::ProtocolError)
                                | None => {}
                            }
                        }
                        MsgType::Request | MsgType::Event | MsgType::Response => {
                            dispatch_server_request(&shared, &conn, msg.msg_id, msg.payload);
                        }
                    }
                }
            }
        }
        if should_close {
            break;
        }
    }

    conn.close_notify.notify_waiters();
    let _ = write_task.await;

    let removed = shared
        .clients
        .write()
        .ok()
        .and_then(|mut m| m.remove(&conn.handle))
        .is_some();
    if removed || shared.running.load(Ordering::Acquire) {
        // 通知业务层：客户断开连接（msg_kind = 1）
        dispatch_server_lifecycle(&shared, &conn, 1);
    }
}
