//! ERPC 客户端底层会话状态、TCP/TLS 建连协商与 Tokio 全双工读写保活循环。

use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use edk::abi::MDataInf;
use edk::host::AsyncTask;
use serde_json::Value;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::TcpStream;
use tokio::sync::{mpsc, oneshot, Notify};
use tokio_rustls::TlsConnector;

use super::ErpcClient;
use crate::protocol::*;
use crate::runtime::{
    complete_task_json_bytes, complete_task_json_value, invoke_client_callback, ClientDelivery,
};
use crate::tls::ClientTlsState;

const CLIENT_OUTBOUND_CAP: usize = 512;

pub(super) struct RpcTaskWaiter {
    pub(super) tid: i64,
    pub(super) method: String,
    pub(super) rpc_tag: String,
    pub(super) err_lock: Arc<Mutex<String>>,
    pub(super) code_atom: Arc<AtomicI32>,
    pub(super) deadline: Instant,
}

pub(super) enum PendingWaiter {
    Oneshot(oneshot::Sender<Vec<u8>>),
    RpcTask(RpcTaskWaiter),
}

pub(super) struct PendingMap {
    pub(super) entries: HashMap<String, PendingWaiter>,
    pub(super) earliest_rpc: Option<Instant>,
}

impl PendingMap {
    fn new() -> Self {
        Self {
            entries: HashMap::new(),
            earliest_rpc: None,
        }
    }
}

pub(super) struct ClientSession {
    pub(super) sync_mode: bool,
    pub(super) proto_ver: u8, // 2 = ERPC 2.0 (默认), 1 = ERPC 1.0
    pub(super) callback_addr: usize,
    pub(super) connected: AtomicBool,
    pub(super) retired: AtomicBool,
    pub(super) frag_size: AtomicU32,
    pub(super) msg_seq: AtomicU64,
    pub(super) ctrl_seq: AtomicU64,
    pub(super) tx: mpsc::Sender<Vec<u8>>,
    pub(super) close_notify: Arc<Notify>,
    pub(super) timeout_notify: Arc<Notify>,
    pub(super) pending_sync: Mutex<PendingMap>,
    pub(super) pending_pong: Mutex<Option<([u8; 8], oneshot::Sender<()>)>>,
}

impl ClientSession {
    pub(super) fn next_msg_id(&self) -> String {
        let s = self.msg_seq.fetch_add(1, Ordering::Relaxed);
        if self.proto_ver == VERSION_V1 {
            format_msg_id_v1(s)
        } else {
            format_msg_id_v2(s)
        }
    }

    pub(super) fn next_ctrl_id(&self) -> String {
        let s = self.ctrl_seq.fetch_add(1, Ordering::Relaxed);
        format_msg_id_v2(s)
    }

    fn fail_all_pending(&self) {
        let drained: Vec<PendingWaiter> = if let Ok(mut map) = self.pending_sync.lock() {
            map.earliest_rpc = None;
            map.entries.drain().map(|(_, v)| v).collect()
        } else {
            Vec::new()
        };
        if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
            for waiter in drained {
                if let PendingWaiter::RpcTask(w) = waiter {
                    let msg = "RPC连接已中断";
                    ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 503, msg);
                    unsafe {
                        complete_rpc_error(avt, w.tid, 503, msg, &w.method, &w.rpc_tag);
                    }
                }
            }
        }
        if let Ok(mut p) = self.pending_pong.lock() {
            p.take();
        }
    }

    fn sweep_expired_rpc_tasks(&self) -> Option<Instant> {
        let now = Instant::now();
        let mut expired: Vec<(String, RpcTaskWaiter)> = Vec::new();
        let next_deadline = {
            let Ok(mut map) = self.pending_sync.lock() else {
                return None;
            };
            let mut expired_keys = Vec::new();
            let mut earliest: Option<Instant> = None;
            for (k, v) in map.entries.iter() {
                if let PendingWaiter::RpcTask(w) = v {
                    if w.deadline <= now {
                        expired_keys.push(k.clone());
                    } else {
                        earliest = Some(match earliest {
                            Some(cur) => cur.min(w.deadline),
                            None => w.deadline,
                        });
                    }
                }
            }
            for k in expired_keys {
                if let Some(PendingWaiter::RpcTask(w)) = map.entries.remove(&k) {
                    expired.push((k, w));
                }
            }
            map.earliest_rpc = earliest;
            earliest
        };
        if !expired.is_empty() {
            let avt_opt = unsafe { edk::host::async_vtable().as_ref() };
            let connected = self.connected.load(Ordering::Acquire);
            for (msg_id, w) in expired {
                if connected {
                    if self.proto_ver == VERSION_V1 {
                        if let Some(cancel) = encode_v1_cancel(&msg_id) {
                            let _ = self.tx.try_send(cancel);
                        }
                    } else {
                        let cid = self.next_ctrl_id();
                        let _ = self.tx.try_send(encode_v2_control(
                            &cid,
                            ControlCode::Cancel,
                            msg_id.as_bytes(),
                        ));
                    }
                }
                let msg = "RPC请求超时";
                ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 408, msg);
                if let Some(avt) = avt_opt {
                    unsafe {
                        complete_rpc_error(avt, w.tid, 408, msg, &w.method, &w.rpc_tag);
                    }
                }
            }
        }
        next_deadline
    }
}

// A client may be dropped while DNS or TCP is pending. Only this shared
// connection state crosses the await, never an Easy object slot or &ErpcClient.
#[derive(Default)]
pub(super) struct ClientLink {
    pub(super) pending: Option<oneshot::Sender<()>>,
    pub(super) active: Option<(Arc<ClientSession>, tokio::task::JoinHandle<()>)>,
}

pub(super) enum ClientTransport {
    Plain(TcpStream),
    Tls(tokio_rustls::client::TlsStream<TcpStream>),
}

impl From<TcpStream> for ClientTransport {
    fn from(stream: TcpStream) -> Self {
        Self::Plain(stream)
    }
}

impl From<tokio_rustls::client::TlsStream<TcpStream>> for ClientTransport {
    fn from(stream: tokio_rustls::client::TlsStream<TcpStream>) -> Self {
        Self::Tls(stream)
    }
}

async fn dial_transport(
    endpoint: &str,
    host: &str,
    tls: Option<&ClientTlsState>,
) -> Result<ClientTransport, ConnectError> {
    let tcp = TcpStream::connect(endpoint)
        .await
        .map_err(|e| (503, format!("连接失败：{e}")))?;
    let _ = tcp.set_nodelay(true);
    if let Some(tls_state) = tls {
        let sni = tls_state.resolve_server_name(host)?;
        let connector = TlsConnector::from(Arc::clone(&tls_state.config));
        let tls_stream = connector
            .connect(sni, tcp)
            .await
            .map_err(|e| (503, format!("TLS握手失败：{e}")))?;
        Ok(ClientTransport::Tls(tls_stream))
    } else {
        Ok(ClientTransport::Plain(tcp))
    }
}

impl ClientLink {
    pub(super) fn disconnect(&mut self) {
        self.pending.take();
        if let Some((s, io)) = self.active.take() {
            s.retired.store(true, Ordering::Release);
            if s.connected.swap(false, Ordering::AcqRel) {
                if s.proto_ver == VERSION_V1 {
                    let _ = s.tx.try_send(encode_v1_close());
                } else {
                    let body = encode_ctrl_close("client disconnect");
                    let id = s.next_ctrl_id();
                    let _ = s
                        .tx
                        .try_send(encode_v2_control(&id, ControlCode::Close, &body));
                }
            }
            s.fail_all_pending();
            s.close_notify.notify_waiters();
            io.abort();
        }
    }

    pub(super) fn install(
        &mut self,
        transport: impl Into<ClientTransport>,
        proto_ver: u8,
        sync_mode: bool,
        callback_addr: usize,
    ) {
        let (tx, rx) = mpsc::channel::<Vec<u8>>(CLIENT_OUTBOUND_CAP);
        let sess = Arc::new(ClientSession {
            sync_mode,
            proto_ver,
            callback_addr,
            connected: AtomicBool::new(true),
            retired: AtomicBool::new(false),
            frag_size: AtomicU32::new(DEFAULT_FRAGMENT_SIZE as u32),
            msg_seq: AtomicU64::new(0),
            ctrl_seq: AtomicU64::new(50_000_000),
            tx,
            close_notify: Arc::new(Notify::new()),
            timeout_notify: Arc::new(Notify::new()),
            pending_sync: Mutex::new(PendingMap::new()),
            pending_pong: Mutex::new(None),
        });

        // ERPC 2.0 连接建立后立即发送 HELLO + SETTINGS（与 go-erpc / kkmsecV2 保持一致）
        if proto_ver == VERSION_V2 {
            let hello = encode_ctrl_hello(&[VERSION_V2]);
            let id1 = sess.next_ctrl_id();
            let _ = sess
                .tx
                .try_send(encode_v2_control(&id1, ControlCode::Hello, &hello));
            let settings = encode_ctrl_settings(&ConnSettings::default());
            let id2 = sess.next_ctrl_id();
            let _ = sess
                .tx
                .try_send(encode_v2_control(&id2, ControlCode::Settings, &settings));
        }

        let io = match transport.into() {
            ClientTransport::Plain(stream) => {
                let _ = stream.set_nodelay(true);
                let (reader, writer) = stream.into_split();
                tokio::spawn(run_client_io(reader, writer, Arc::clone(&sess), rx))
            }
            ClientTransport::Tls(stream) => {
                let (reader, writer) = tokio::io::split(stream);
                tokio::spawn(run_client_io(reader, writer, Arc::clone(&sess), rx))
            }
        };
        self.active = Some((sess, io));
    }
}

pub(super) struct ConnectAttempt {
    pub(super) link: Arc<Mutex<ClientLink>>,
    pub(super) cancelled: oneshot::Receiver<()>,
    pub(super) endpoint: String,
    pub(super) host: String,
    pub(super) tls: Option<Arc<ClientTlsState>>,
    pub(super) proto_ver: u8,
    pub(super) sync_mode: bool,
    pub(super) callback_addr: usize,
}

pub(super) type ConnectError = (i32, String);

impl ConnectAttempt {
    pub(super) async fn run(mut self, timeout_ms: i32, task: Option<&AsyncTask>) -> Result<(), ConnectError> {
        let timeout = if timeout_ms <= 0 { 10_000 } else { timeout_ms as u64 };
        let result = tokio::select! {
            biased;
            _ = &mut self.cancelled => return Err((499, "连接已取消".into())),
            value = tokio::time::timeout(
                Duration::from_millis(timeout),
                dial_transport(&self.endpoint, &self.host, self.tls.as_deref()),
            ) => value,
        };

        // A disconnect and another connect can race with a successful dial.
        // The old receiver must still own the current attempt before publishing.
        let mut link = self.link.lock().unwrap_or_else(|e| e.into_inner());
        if !matches!(self.cancelled.try_recv(), Err(oneshot::error::TryRecvError::Empty)) {
            return Err((499, "连接已取消".into()));
        }
        link.pending.take();
        if task.is_some_and(AsyncTask::is_done) {
            return Err((499, "连接已取消".into()));
        }
        let transport = result.map_err(|_| (408, "连接超时".to_string()))??;
        link.install(transport, self.proto_ver, self.sync_mode, self.callback_addr);
        Ok(())
    }
}


pub(super) unsafe fn complete_rpc_error(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    code: i32,
    msg: &str,
    method: &str,
    trace: &str,
) {
    if (avt.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
        (avt.complete_error_trace)(
            tid,
            code,
            msg.as_ptr(),
            msg.len(),
            method.as_ptr(),
            method.len(),
            trace.as_ptr(),
            trace.len(),
        );
    } else {
        (avt.complete_error)(
            tid,
            code,
            msg.as_ptr(),
            msg.len(),
            method.as_ptr(),
            method.len(),
        );
    }
}

// ============================================================================
// Tokio 客户端读写与保活循环
// ============================================================================

async fn run_client_io<R, W>(
    mut reader: R,
    mut writer: W,
    sess: Arc<ClientSession>,
    mut rx: mpsc::Receiver<Vec<u8>>,
) where
    R: AsyncRead + Unpin + Send + 'static,
    W: AsyncWrite + Unpin + Send + 'static,
{
    let write_close = Arc::clone(&sess.close_notify);
    // Aborting this connection must also stop a writer blocked in write_all
    // or a keepalive that has not subscribed to close_notify yet.
    let mut workers = tokio::task::JoinSet::new();
    workers.spawn(async move {
        loop {
            tokio::select! {
                _ = write_close.notified() => {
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

    // V2 后台保活任务（空闲 30s 发 PING，10s 内未回 PONG 判定连接失效）
    if sess.proto_ver == VERSION_V2 {
        let s_ping = Arc::clone(&sess);
        workers.spawn(async move {
            let mut nonce_counter = 1u64;
            loop {
                tokio::select! {
                    _ = s_ping.close_notify.notified() => break,
                    _ = tokio::time::sleep(Duration::from_secs(30)) => {}
                }
                if !s_ping.connected.load(Ordering::Acquire) {
                    break;
                }
                let nonce = nonce_counter.to_le_bytes();
                nonce_counter += 1;
                let (ptx, prx) = oneshot::channel::<()>();
                if let Ok(mut g) = s_ping.pending_pong.lock() {
                    *g = Some((nonce, ptx));
                }
                let id = s_ping.next_ctrl_id();
                if s_ping
                    .tx
                    .try_send(encode_v2_control(&id, ControlCode::Ping, &nonce))
                    .is_err()
                {
                    s_ping.close_notify.notify_waiters();
                    break;
                }
                let pong_ok = tokio::select! {
                    _ = s_ping.close_notify.notified() => break,
                    res = tokio::time::timeout(Duration::from_secs(10), prx) => matches!(res, Ok(Ok(()))),
                };
                if !pong_ok {
                    s_ping.close_notify.notify_waiters();
                    break;
                }
            }
        });
    }

    // 轻量级连接级超时回收器（单连接仅 1 个定时分支，无需为单次 RPC 额外创建异步任务或定时器）
    {
        let s_to = Arc::clone(&sess);
        workers.spawn(async move {
            loop {
                let next_dl = s_to.sweep_expired_rpc_tasks();
                match next_dl {
                    Some(dl) => {
                        let sleep_dur = dl.saturating_duration_since(Instant::now());
                        tokio::select! {
                            _ = s_to.close_notify.notified() => break,
                            _ = s_to.timeout_notify.notified() => {}
                            _ = tokio::time::sleep(sleep_dur) => {}
                        }
                    }
                    None => {
                        tokio::select! {
                            _ = s_to.close_notify.notified() => break,
                            _ = s_to.timeout_notify.notified() => {}
                        }
                    }
                }
            }
        });
    }

    let mut parser = StreamParser::new(sess.proto_ver == VERSION_V1);
    let mut read_buf = vec![0u8; 16 * 1024];
    let mut events = Vec::new();
    let mut last_expire = Instant::now();

    loop {
        let n = tokio::select! {
            _ = sess.close_notify.notified() => break,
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

        let mut should_close = false;
        for ev in events.drain(..) {
            match ev {
                ParseEvent::ProtocolError { fatal, .. } => {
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
                            }
                            continue;
                        }
                        deliver_client_payload(&sess, &msg.msg_id, msg.payload);
                        continue;
                    }

                    // V2 自动 ACK
                    if (msg.flags & FLAG_ACK_REQUIRED) != 0 && msg.msg_type != MsgType::Control {
                        let ack_body = encode_ctrl_ack(&msg.msg_id, AckStatus::Ok);
                        let id = sess.next_ctrl_id();
                        let _ = sess
                            .tx
                            .try_send(encode_v2_control(&id, ControlCode::Ack, &ack_body));
                    }

                    match msg.msg_type {
                        MsgType::Control => {
                            if msg.payload.len() < 2 {
                                continue;
                            }
                            let code_raw = u16::from_le_bytes([msg.payload[0], msg.payload[1]]);
                            let body = &msg.payload[2..];
                            match ControlCode::from_u16(code_raw) {
                                Some(ControlCode::Ping) if body.len() == 8 => {
                                    let id = sess.next_ctrl_id();
                                    let _ = sess
                                        .tx
                                        .try_send(encode_v2_control(&id, ControlCode::Pong, body));
                                }
                                Some(ControlCode::Pong) if body.len() == 8 => {
                                    if let Ok(mut g) = sess.pending_pong.lock() {
                                        if let Some((expected, tx)) = g.take() {
                                            if expected.as_slice() == body {
                                                let _ = tx.send(());
                                            }
                                        }
                                    }
                                }
                                Some(ControlCode::Settings) => {
                                    if let Some(peer_s) = decode_ctrl_settings(body) {
                                        let neg = ConnSettings::default().merge_peer(&peer_s);
                                        parser.apply_settings(&neg);
                                        sess.frag_size.store(
                                            neg.max_fragment_size.min(DEFAULT_FRAGMENT_SIZE as u32),
                                            Ordering::Release,
                                        );
                                    }
                                }
                                Some(ControlCode::Close) | Some(ControlCode::GoAway) => {
                                    should_close = true;
                                    break;
                                }
                                _ => {}
                            }
                        }
                        MsgType::Response | MsgType::Event | MsgType::Request => {
                            deliver_client_payload(&sess, &msg.msg_id, msg.payload);
                        }
                    }
                }
            }
        }
        if should_close {
            break;
        }
    }

    let was_connected = sess.connected.swap(false, Ordering::AcqRel);
    sess.fail_all_pending();
    // A peer can close before the writer first polls or during a blocked write.
    // notify_waiters alone cannot wake either case.
    workers.shutdown().await;

    // 异步模式下意外断开时触发回调（msg_kind = 0）
    if was_connected && !sess.sync_mode && sess.callback_addr != 0 {
        let cb = sess.callback_addr;
        let _ = tokio::task::spawn_blocking(move || {
            if sess.retired.load(Ordering::Acquire) { return; }
            invoke_client_callback(cb, ClientDelivery {
                msg_kind: 0,
                payload: Vec::new(),
            });
        })
        .await;
    }
}

fn complete_rpc_task_reply(w: RpcTaskWaiter, reply: Vec<u8>) {
    let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
        return;
    };
    // Zero-serde fast-path for standard server response: {"ok":true,"data":<json>}
    const OK_PREFIX: &[u8] = b"{\"ok\":true,\"data\":";
    if reply.len() > OK_PREFIX.len() + 1 && reply.starts_with(OK_PREFIX) && reply.ends_with(b"}") {
        let data_slice = &reply[OK_PREFIX.len()..reply.len() - 1];
        if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
            let mut h: *mut edk::abi::JsonHandle = ptr::null_mut();
            let rc = unsafe {
                (jvt.parse)(
                    &mut h as *mut *mut edk::abi::JsonHandle,
                    data_slice.as_ptr() as *const core::ffi::c_char,
                    data_slice.len(),
                    None,
                    ptr::null_mut(),
                )
            };
            if rc == 0 && !h.is_null() {
                ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 0, "");
                unsafe {
                    let jb = edk::abi::JsonBox { handle: h };
                    let mut out = MDataInf::zeroed();
                    out.dt_data_type = edk::abi::JSON_DATA_TYPE;
                    out.value.compound_data = &jb as *const edk::abi::JsonBox as *mut c_void;
                    (avt.complete_mdata)(w.tid, &out);
                    (jvt.release)(h);
                }
                return;
            }
            if !h.is_null() {
                unsafe { (jvt.release)(h) };
            }
        } else {
            ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 0, "");
            unsafe { complete_task_json_bytes(avt, w.tid, data_slice) };
            return;
        }
    }

    match serde_json::from_slice::<Value>(&reply) {
        Ok(Value::Object(mut obj)) if obj.contains_key("ok") => {
            let ok_flag = obj.get("ok").and_then(|v| v.as_bool()).unwrap_or(false);
            if ok_flag {
                ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 0, "");
                let data = obj.remove("data").unwrap_or(Value::Null);
                unsafe { complete_task_json_value(avt, w.tid, &data) };
            } else {
                let code = obj.get("code").and_then(|v| v.as_i64()).unwrap_or(500) as i32;
                let code = if code == 0 { 500 } else { code };
                let msg = obj
                    .get("error")
                    .and_then(|v| v.as_str())
                    .unwrap_or("远程RPC执行失败")
                    .to_string();
                let trace = obj
                    .get("trace")
                    .and_then(|v| v.as_str())
                    .filter(|s| !s.is_empty())
                    .map(|s| s.to_string())
                    .unwrap_or_else(|| w.rpc_tag.clone());
                ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, code, &msg);
                unsafe {
                    complete_rpc_error(avt, w.tid, code, &msg, &w.method, &trace);
                }
            }
        }
        Ok(other_json) => {
            ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 0, "");
            unsafe { complete_task_json_value(avt, w.tid, &other_json) };
        }
        Err(_) => {
            let msg = "无效的RPC响应格式";
            ErpcClient::set_last_error_shared(&w.err_lock, &w.code_atom, 502, msg);
            unsafe {
                complete_rpc_error(avt, w.tid, 502, msg, &w.method, &w.rpc_tag);
            }
        }
    }
}

fn deliver_client_payload(sess: &Arc<ClientSession>, msg_id: &str, payload: Vec<u8>) {
    // 优先匹配正在等待响应的同步/协程多路复用请求（支持单连接 .并发 并发多路 RPC）
    let waiter = sess
        .pending_sync
        .lock()
        .ok()
        .and_then(|mut map| map.entries.remove(msg_id));
    if let Some(waiter) = waiter {
        match waiter {
            PendingWaiter::Oneshot(tx) => {
                let _ = tx.send(payload);
            }
            PendingWaiter::RpcTask(w) => {
                complete_rpc_task_reply(w, payload);
            }
        }
        return;
    }
    if !sess.sync_mode && sess.callback_addr != 0 {
        let cb = sess.callback_addr;
        let sess = Arc::clone(sess);
        tokio::task::spawn_blocking(move || {
            if sess.retired.load(Ordering::Acquire) { return; }
            invoke_client_callback(cb, ClientDelivery {
                msg_kind: 1,
                payload,
            });
        });
    }
}
