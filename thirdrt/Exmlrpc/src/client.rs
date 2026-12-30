//! 基于 Tokio 的跨平台高性能远程客户端（默认 ERPC 2.0，可选切 1.0 兼容老服务端）。

use core::ffi::c_void;
use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU32, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use edk::abi::MDataInf;
use edk::host::AsyncTask;
use serde_json::{json, Value};
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::TcpStream;
use tokio::sync::{mpsc, oneshot, Notify};
use tokio_rustls::TlsConnector;

use crate::protocol::*;
use crate::runtime::{
    complete_task_json_bytes, complete_task_json_value, extract_obj_slot, invoke_client_callback,
    tokio_handle, ClientDelivery,
};
use crate::tls::ClientTlsState;

const CLIENT_OUTBOUND_CAP: usize = 512;

struct RpcTaskWaiter {
    tid: i64,
    method: String,
    rpc_tag: String,
    err_lock: Arc<Mutex<String>>,
    code_atom: Arc<AtomicI32>,
    deadline: Instant,
}

enum PendingWaiter {
    Oneshot(oneshot::Sender<Vec<u8>>),
    RpcTask(RpcTaskWaiter),
}

struct PendingMap {
    entries: HashMap<String, PendingWaiter>,
    earliest_rpc: Option<Instant>,
}

impl PendingMap {
    fn new() -> Self {
        Self {
            entries: HashMap::new(),
            earliest_rpc: None,
        }
    }
}

struct ClientSession {
    sync_mode: bool,
    proto_ver: u8, // 2 = ERPC 2.0 (默认), 1 = ERPC 1.0
    callback_addr: usize,
    connected: AtomicBool,
    retired: AtomicBool,
    frag_size: AtomicU32,
    msg_seq: AtomicU64,
    ctrl_seq: AtomicU64,
    tx: mpsc::Sender<Vec<u8>>,
    close_notify: Arc<Notify>,
    timeout_notify: Arc<Notify>,
    pending_sync: Mutex<PendingMap>,
    pending_pong: Mutex<Option<([u8; 8], oneshot::Sender<()>)>>,
}

impl ClientSession {
    fn next_msg_id(&self) -> String {
        let s = self.msg_seq.fetch_add(1, Ordering::Relaxed);
        if self.proto_ver == VERSION_V1 {
            format_msg_id_v1(s)
        } else {
            format_msg_id_v2(s)
        }
    }

    fn next_ctrl_id(&self) -> String {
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
struct ClientLink {
    pending: Option<oneshot::Sender<()>>,
    active: Option<(Arc<ClientSession>, tokio::task::JoinHandle<()>)>,
}

enum ClientTransport {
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
    fn disconnect(&mut self) {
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

    fn install(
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

        // ERPC 2.0 连接建立后立即发送 HELLO + SETTINGS（与 go-erpc / kkmsecV2 对齐）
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

struct ConnectAttempt {
    link: Arc<Mutex<ClientLink>>,
    cancelled: oneshot::Receiver<()>,
    endpoint: String,
    host: String,
    tls: Option<Arc<ClientTlsState>>,
    proto_ver: u8,
    sync_mode: bool,
    callback_addr: usize,
}

type ConnectError = (i32, String);

impl ConnectAttempt {
    async fn run(mut self, timeout_ms: i32, task: Option<&AsyncTask>) -> Result<(), ConnectError> {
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

pub struct ErpcClient {
    preferred_proto: AtomicU8, // 默认 2 (ERPC 2.0)
    link: Arc<Mutex<ClientLink>>,
    tls_config: Mutex<Option<Arc<ClientTlsState>>>,
    last_error: Arc<Mutex<String>>,
    last_err_code: Arc<AtomicI32>,
}

impl ErpcClient {
    pub fn new() -> Self {
        Self {
            preferred_proto: AtomicU8::new(VERSION_V2),
            link: Arc::new(Mutex::new(ClientLink::default())),
            tls_config: Mutex::new(None),
            last_error: Arc::new(Mutex::new(String::new())),
            last_err_code: Arc::new(AtomicI32::new(0)),
        }
    }

    pub fn configure_tls(
        &self,
        ca_cert_path: Option<&str>,
        skip_verify: bool,
        client_cert_path: Option<&str>,
        client_key_path: Option<&str>,
        sni_hostname: Option<&str>,
    ) -> bool {
        match crate::tls::build_client_tls_state(
            ca_cert_path,
            skip_verify,
            client_cert_path,
            client_key_path,
            sni_hostname,
        ) {
            Ok(state) => {
                if let Ok(mut g) = self.tls_config.lock() {
                    *g = Some(state);
                }
                ErpcClient::set_last_error_shared(&self.last_error, &self.last_err_code, 0, "");
                true
            }
            Err(msg) => {
                ErpcClient::set_last_error_shared(&self.last_error, &self.last_err_code, 400, &msg);
                false
            }
        }
    }

    fn current_tls_state(&self) -> Option<Arc<ClientTlsState>> {
        self.tls_config.lock().ok().and_then(|g| g.clone())
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .lock()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    pub fn last_err_code(&self) -> i32 {
        self.last_err_code.load(Ordering::Acquire)
    }

    fn set_last_error_shared(
        err_lock: &Mutex<String>,
        code_atom: &AtomicI32,
        code: i32,
        msg: &str,
    ) {
        code_atom.store(code, Ordering::Release);
        if let Ok(mut g) = err_lock.lock() {
            g.clear();
            g.push_str(msg);
        }
    }

    pub fn set_protocol_version(&self, ver: i32) -> bool {
        match ver {
            1 => {
                self.preferred_proto.store(VERSION_V1, Ordering::Release);
                true
            }
            2 => {
                self.preferred_proto.store(VERSION_V2, Ordering::Release);
                true
            }
            _ => false,
        }
    }

    fn session(&self) -> Option<Arc<ClientSession>> {
        self.link.lock().ok()?.active.as_ref().map(|(s, _)| Arc::clone(s))
    }

    pub fn is_connected(&self) -> bool {
        self.session().is_some_and(|s| s.connected.load(Ordering::Acquire))
    }

    fn begin_connect(
        &self,
        port: i32,
        host: &str,
        sync_mode: bool,
        callback_addr: usize,
    ) -> Result<ConnectAttempt, ConnectError> {
        let host_trimmed = host.trim();
        if !(1..=65535).contains(&port) || host_trimmed.is_empty() {
            return Err((400, "服务器地址不能为空，端口号应在 1 到 65535 之间".into()));
        }
        if !sync_mode && callback_addr == 0 {
            return Err((400, "回调请求方式必须指定处理函数".into()));
        }
        let endpoint = if host_trimmed.contains(':') && !host_trimmed.starts_with('[') {
            format!("[{host_trimmed}]:{port}")
        } else {
            format!("{host_trimmed}:{port}")
        };
        let tls = self.current_tls_state();
        let mut link = self.link.lock().unwrap_or_else(|e| e.into_inner());
        if link.pending.as_ref().is_some_and(|pending| !pending.is_closed()) {
            return Err((409, "客户端正在连接".into()));
        }
        link.disconnect();
        let (cancel, cancelled) = oneshot::channel();
        link.pending = Some(cancel);
        Ok(ConnectAttempt {
            link: Arc::clone(&self.link),
            cancelled,
            endpoint,
            host: host_trimmed.to_string(),
            tls,
            proto_ver: self.preferred_proto.load(Ordering::Acquire),
            sync_mode,
            callback_addr,
        })
    }

    pub fn connect(&self, port: i32, host: &str, sync_mode: bool, callback_addr: usize) -> bool {
        let attempt = match self.begin_connect(port, host, sync_mode, callback_addr) {
            Ok(a) => a,
            Err((code, msg)) => {
                ErpcClient::set_last_error_shared(&self.last_error, &self.last_err_code, code, &msg);
                return false;
            }
        };
        match tokio_handle().block_on(attempt.run(0, None)) {
            Ok(()) => {
                ErpcClient::set_last_error_shared(&self.last_error, &self.last_err_code, 0, "");
                true
            }
            Err((code, msg)) => {
                ErpcClient::set_last_error_shared(&self.last_error, &self.last_err_code, code, &msg);
                false
            }
        }
    }

    pub fn connect_coro(
        &self,
        port: i32,
        host: &str,
        sync_mode: bool,
        callback_addr: usize,
        timeout_ms: i32,
        task: AsyncTask,
    ) {
        let err_lock = Arc::clone(&self.last_error);
        let code_atom = Arc::clone(&self.last_err_code);
        match self.begin_connect(port, host, sync_mode, callback_addr) {
            Err((code, msg)) => {
                ErpcClient::set_last_error_shared(&err_lock, &code_atom, code, &msg);
                task.fail(code, &msg);
            }
            Ok(attempt) => {
                tokio_handle().spawn(async move {
                    match attempt.run(timeout_ms, Some(&task)).await {
                        Ok(()) => {
                            ErpcClient::set_last_error_shared(&err_lock, &code_atom, 0, "");
                            task.complete_bool(true);
                        }
                        Err((code, msg)) => {
                            ErpcClient::set_last_error_shared(&err_lock, &code_atom, code, &msg);
                            task.fail(code, &msg);
                        }
                    }
                });
            }
        }
    }

    pub fn disconnect(&self) {
        self.link.lock().unwrap_or_else(|e| e.into_inner()).disconnect();
    }

    /// 同步发送请求：返回 `(status, payload)`，status: `1`=成功, `0`=超时, `-1`=错误/未连接。
    pub fn send_sync(&self, payload: &[u8], timeout_ms: i32) -> (i32, Option<Vec<u8>>) {
        if timeout_ms < 0 {
            return (-1, None);
        }
        let Some(sess) = self.session() else {
            return (-1, None);
        };
        if !sess.sync_mode || !sess.connected.load(Ordering::Acquire) {
            return (-1, None);
        }

        let msg_id = sess.next_msg_id();
        let frag = sess.frag_size.load(Ordering::Acquire) as usize;
        let wire = if sess.proto_ver == VERSION_V1 {
            match encode_v1_message(&msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return (-1, None),
            }
        } else {
            match encode_v2_message(MsgType::Request, 0, &msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return (-1, None),
            }
        };

        let (resp_tx, resp_rx) = oneshot::channel::<Vec<u8>>();
        if let Ok(mut map) = sess.pending_sync.lock() {
            map.entries
                .insert(msg_id.clone(), PendingWaiter::Oneshot(resp_tx));
        }

        let rt = tokio_handle();
        let send_ok = rt.block_on(async { sess.tx.send(wire).await.is_ok() });
        if !send_ok {
            if let Ok(mut map) = sess.pending_sync.lock() {
                map.entries.remove(&msg_id);
            }
            return (-1, None);
        }

        let wait_dur = if timeout_ms == 0 {
            Duration::from_secs(3600 * 24)
        } else {
            Duration::from_millis(timeout_ms as u64)
        };

        match rt.block_on(async { tokio::time::timeout(wait_dur, resp_rx).await }) {
            Ok(Ok(reply)) => (1, Some(reply)),
            Ok(Err(_)) => (-1, None), // 连接中断导致 sender 被 drop
            Err(_) => {
                // 超时：清理挂起表并发送 CANCEL 通知服务端取消响应
                if let Ok(mut map) = sess.pending_sync.lock() {
                    map.entries.remove(&msg_id);
                }
                if sess.connected.load(Ordering::Acquire) {
                    if sess.proto_ver == VERSION_V1 {
                        if let Some(cancel) = encode_v1_cancel(&msg_id) {
                            let _ = sess.tx.try_send(cancel);
                        }
                    } else {
                        let cid = sess.next_ctrl_id();
                        let _ = sess.tx.try_send(encode_v2_control(
                            &cid,
                            ControlCode::Cancel,
                            msg_id.as_bytes(),
                        ));
                    }
                }
                (0, None)
            }
        }
    }

    pub fn send_async(&self, payload: &[u8]) -> bool {
        let Some(sess) = self.session() else {
            return false;
        };
        if sess.sync_mode || !sess.connected.load(Ordering::Acquire) {
            return false;
        }
        let msg_id = sess.next_msg_id();
        let frag = sess.frag_size.load(Ordering::Acquire) as usize;
        let wire = if sess.proto_ver == VERSION_V1 {
            match encode_v1_message(&msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return false,
            }
        } else {
            match encode_v2_message(MsgType::Request, 0, &msg_id, payload, frag) {
                Ok(w) => w,
                Err(_) => return false,
            }
        };
        tokio_handle().block_on(async { sess.tx.send(wire).await.is_ok() })
    }

    /// 零阻塞协程发送原始请求（文本/字节集），返回 krnln 异步任务句柄。
    pub fn send_coro(&self, payload: Vec<u8>, timeout_ms: i32, as_text: bool) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let sess_opt = self.session();
        let err_lock = Arc::clone(&self.last_error);
        let code_atom = Arc::clone(&self.last_err_code);
        let eff_to = if timeout_ms <= 0 { 30_000 } else { timeout_ms };

        tokio_handle().spawn(async move {
            let res = match sess_opt {
                Some(sess) => send_and_await_session(sess, payload, eff_to).await,
                None => Err((503, "客户端未连接".to_string())),
            };
            match res {
                Ok(reply) => {
                    ErpcClient::set_last_error_shared(&err_lock, &code_atom, 0, "");
                    unsafe {
                        if as_text {
                            (avt.complete_text_utf8)(tid, reply.as_ptr(), reply.len());
                        } else {
                            (avt.complete_bin)(tid, reply.as_ptr(), reply.len());
                        }
                    }
                }
                Err((code, msg)) => {
                    ErpcClient::set_last_error_shared(&err_lock, &code_atom, code, &msg);
                    unsafe {
                        if as_text {
                            (avt.complete_text_utf8)(tid, ptr::null(), 0);
                        } else {
                            (avt.complete_bin)(tid, ptr::null(), 0);
                        }
                    }
                }
            }
        });
        tid
    }

    /// 零阻塞协程调用声明式 `@eRPC方法`，返回原生 `JSON`，远端错误自动通过 `AsyncVTable::complete_error` 传播。
    pub fn call_rpc_coro(&self, method: String, params: Value, timeout_ms: i32) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let sess_opt = self.session();
        let err_lock = Arc::clone(&self.last_error);
        let code_atom = Arc::clone(&self.last_err_code);
        let eff_to = if timeout_ms <= 0 { 30_000 } else { timeout_ms };
        let rpc_tag = format!("RPC[{}]", method);

        // Fast-path: encode & try_send synchronously on caller thread so write_task wakes immediately
        // without waiting for an extra Tokio task schedule on the outbound leg.
        let Some(sess) = sess_opt else {
            let msg = "客户端未连接";
            ErpcClient::set_last_error_shared(&err_lock, &code_atom, 503, msg);
            unsafe { complete_rpc_error(avt, tid, 503, msg, &method, &rpc_tag) };
            return tid;
        };
        if !sess.connected.load(Ordering::Acquire) {
            let msg = "客户端未连接";
            ErpcClient::set_last_error_shared(&err_lock, &code_atom, 503, msg);
            unsafe { complete_rpc_error(avt, tid, 503, msg, &method, &rpc_tag) };
            return tid;
        }
        let env = json!({
            "method": &method,
            "params": params
        });
        let payload = match serde_json::to_vec(&env) {
            Ok(v) => v,
            Err(e) => {
                let msg = format!("序列化RPC请求失败: {e}");
                ErpcClient::set_last_error_shared(&err_lock, &code_atom, 400, &msg);
                unsafe { complete_rpc_error(avt, tid, 400, &msg, &method, &rpc_tag) };
                return tid;
            }
        };
        let msg_id = sess.next_msg_id();
        let frag = sess.frag_size.load(Ordering::Acquire) as usize;
        let wire = if sess.proto_ver == VERSION_V1 {
            match encode_v1_message(&msg_id, &payload, frag) {
                Ok(w) => w,
                Err(_) => {
                    let msg = "编码 ERPC 1.0 请求失败";
                    ErpcClient::set_last_error_shared(&err_lock, &code_atom, 400, msg);
                    unsafe { complete_rpc_error(avt, tid, 400, msg, &method, &rpc_tag) };
                    return tid;
                }
            }
        } else {
            match encode_v2_message(MsgType::Request, 0, &msg_id, &payload, frag) {
                Ok(w) => w,
                Err(_) => {
                    let msg = "编码 ERPC 2.0 请求失败";
                    ErpcClient::set_last_error_shared(&err_lock, &code_atom, 400, msg);
                    unsafe { complete_rpc_error(avt, tid, 400, msg, &method, &rpc_tag) };
                    return tid;
                }
            }
        };

        let deadline = Instant::now() + Duration::from_millis(eff_to as u64);
        let waiter = PendingWaiter::RpcTask(RpcTaskWaiter {
            tid,
            method: method.clone(),
            rpc_tag: rpc_tag.clone(),
            err_lock: Arc::clone(&err_lock),
            code_atom: Arc::clone(&code_atom),
            deadline,
        });
        let should_wake_timer = if let Ok(mut map) = sess.pending_sync.lock() {
            map.entries.insert(msg_id.clone(), waiter);
            let earlier = map.earliest_rpc.map(|e| deadline < e).unwrap_or(true);
            if earlier {
                map.earliest_rpc = Some(deadline);
            }
            earlier
        } else {
            false
        };
        if should_wake_timer {
            sess.timeout_notify.notify_one();
        }

        match sess.tx.try_send(wire) {
            Ok(()) => {}
            Err(tokio::sync::mpsc::error::TrySendError::Full(w)) => {
                let sess_c = Arc::clone(&sess);
                let msg_id_c = msg_id;
                tokio_handle().spawn(async move {
                    if sess_c.tx.send(w).await.is_err() {
                        let removed = sess_c
                            .pending_sync
                            .lock()
                            .ok()
                            .and_then(|mut map| map.entries.remove(&msg_id_c));
                        if let Some(PendingWaiter::RpcTask(rw)) = removed {
                            let msg = "发送RPC请求失败";
                            ErpcClient::set_last_error_shared(&rw.err_lock, &rw.code_atom, 503, msg);
                            if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
                                unsafe {
                                    complete_rpc_error(avt, rw.tid, 503, msg, &rw.method, &rw.rpc_tag);
                                }
                            }
                        }
                    }
                });
            }
            Err(tokio::sync::mpsc::error::TrySendError::Closed(_)) => {
                let removed = sess
                    .pending_sync
                    .lock()
                    .ok()
                    .and_then(|mut map| map.entries.remove(&msg_id));
                if let Some(PendingWaiter::RpcTask(rw)) = removed {
                    let msg = "发送RPC请求失败";
                    ErpcClient::set_last_error_shared(&rw.err_lock, &rw.code_atom, 503, msg);
                    unsafe { complete_rpc_error(avt, rw.tid, 503, msg, &rw.method, &rw.rpc_tag) };
                }
            }
        }
        tid
    }
}

unsafe fn complete_rpc_error(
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

async fn send_and_await_session(
    sess: Arc<ClientSession>,
    payload: Vec<u8>,
    timeout_ms: i32,
) -> Result<Vec<u8>, (i32, String)> {
    if !sess.connected.load(Ordering::Acquire) {
        return Err((503, "客户端未连接".to_string()));
    }
    let msg_id = sess.next_msg_id();
    let frag = sess.frag_size.load(Ordering::Acquire) as usize;
    let wire = if sess.proto_ver == VERSION_V1 {
        encode_v1_message(&msg_id, &payload, frag)
            .map_err(|_| (400, "编码 ERPC 1.0 请求失败".to_string()))?
    } else {
        encode_v2_message(MsgType::Request, 0, &msg_id, &payload, frag)
            .map_err(|_| (400, "编码 ERPC 2.0 请求失败".to_string()))?
    };

    let (resp_tx, resp_rx) = oneshot::channel::<Vec<u8>>();
    if let Ok(mut map) = sess.pending_sync.lock() {
        map.entries.insert(msg_id.clone(), PendingWaiter::Oneshot(resp_tx));
    }

    if sess.tx.send(wire).await.is_err() {
        if let Ok(mut map) = sess.pending_sync.lock() {
            map.entries.remove(&msg_id);
        }
        return Err((503, "发送RPC请求失败".to_string()));
    }

    let wait_dur = if timeout_ms <= 0 {
        Duration::from_secs(3600 * 24)
    } else {
        Duration::from_millis(timeout_ms as u64)
    };

    match tokio::time::timeout(wait_dur, resp_rx).await {
        Ok(Ok(reply)) => Ok(reply),
        Ok(Err(_)) => Err((503, "RPC连接已中断".to_string())),
        Err(_) => {
            if let Ok(mut map) = sess.pending_sync.lock() {
                map.entries.remove(&msg_id);
            }
            if sess.connected.load(Ordering::Acquire) {
                if sess.proto_ver == VERSION_V1 {
                    if let Some(cancel) = encode_v1_cancel(&msg_id) {
                        let _ = sess.tx.try_send(cancel);
                    }
                } else {
                    let cid = sess.next_ctrl_id();
                    let _ = sess.tx.try_send(encode_v2_control(
                        &cid,
                        ControlCode::Cancel,
                        msg_id.as_bytes(),
                    ));
                }
            }
            Err((408, "RPC请求超时".to_string()))
        }
    }
}

impl Drop for ErpcClient {
    fn drop(&mut self) {
        self.disconnect();
    }
}

// ============================================================================
// 对象实例绑定到 SDT_INT_PTR 隐藏槽位
// ============================================================================

pub fn ctor_client(args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        return;
    };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let cli = Box::new(ErpcClient::new());
        *slot = Box::into_raw(cli) as *mut c_void;
    }
}

pub fn dtor_client(args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        return;
    };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let raw = *slot as *mut ErpcClient;
        if !raw.is_null() {
            *slot = ptr::null_mut();
            drop(Box::from_raw(raw));
        }
    }
}

pub unsafe fn borrow_client_or_init<'a>(args: &[MDataInf]) -> Option<&'a ErpcClient> {
    let a0 = args.first()?;
    let slot = extract_obj_slot(a0);
    if slot.is_null() {
        return None;
    }
    if (*slot).is_null() {
        let cli = Box::new(ErpcClient::new());
        *slot = Box::into_raw(cli) as *mut c_void;
    }
    Some(&*(*slot as *const ErpcClient))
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

    // 轻量级连接级超时回收器（单连接仅 1 个定时分支，零 per-RPC spawn/timer 开销）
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

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::{lookup_client_delivery, lookup_server_delivery};
    use crate::server::ErpcServer;
    use std::sync::atomic::AtomicUsize;

    static TEST_SRV: Mutex<Option<usize>> = Mutex::new(None);
    static ASYNC_RECV: Mutex<Vec<Vec<u8>>> = Mutex::new(Vec::new());
    static ASYNC_DISCONNECTS: AtomicUsize = AtomicUsize::new(0);

    unsafe extern "system" fn echo_server_cb(msg_addr: isize) {
        let Some(d) = lookup_server_delivery(msg_addr as i32) else {
            return;
        };
        if d.msg_kind != 2 {
            return;
        }
        let srv_ptr = *TEST_SRV.lock().unwrap();
        let Some(ptr_val) = srv_ptr else {
            return;
        };
        let srv = &*(ptr_val as *const ErpcServer);
        if d.payload == b"SLEEP" {
            std::thread::sleep(Duration::from_millis(250));
        }
        let mut resp = b"ECHO:".to_vec();
        resp.extend_from_slice(&d.payload);
        let _ = srv.send_to_request_code(&d.req_code, &resp);
    }

    unsafe extern "system" fn async_client_cb(msg_addr: isize) {
        let Some(d) = lookup_client_delivery(msg_addr as i32) else {
            return;
        };
        if d.msg_kind == 1 {
            ASYNC_RECV.lock().unwrap().push(d.payload.clone());
        } else if d.msg_kind == 0 {
            ASYNC_DISCONNECTS.fetch_add(1, Ordering::SeqCst);
        }
    }

    #[tokio::test]
    async fn peer_eof_before_writer_poll_reports_disconnect() {
        static CLOSED: AtomicUsize = AtomicUsize::new(0);
        unsafe extern "system" fn on_message(token: isize) {
            if lookup_client_delivery(token as i32).is_some_and(|d| d.msg_kind == 0) {
                CLOSED.fetch_add(1, Ordering::SeqCst);
            }
        }

        // Make EOF readable before the first read task poll. On the single-thread
        // runtime the writer cannot subscribe to close_notify until that poll yields.
        let listener = std::net::TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let stream = TcpStream::connect(listener.local_addr().unwrap()).await.unwrap();
        drop(listener.accept().unwrap());
        stream.readable().await.unwrap();
        let mut link = ClientLink::default();
        link.install(stream, VERSION_V1, false, on_message as *const () as usize);
        let (_, io) = link.active.as_mut().unwrap();
        tokio::time::timeout(Duration::from_secs(1), io).await.unwrap().unwrap();
        assert_eq!(CLOSED.load(Ordering::SeqCst), 1);
    }

    #[test]
    fn cancelled_dial_cannot_displace_reconnection() {
        let listener = std::net::TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = listener.local_addr().unwrap().port() as i32;
        let client = ErpcClient::new();
        let begin = || client.begin_connect(port, "127.0.0.1", true, 0);
        let first = begin().unwrap();
        assert!(matches!(begin(), Err((409, _))));
        client.disconnect();
        let next = begin().unwrap();
        let rt = tokio_handle();
        assert!(matches!(rt.block_on(first.run(1000, None)), Err((499, _))));
        assert!(matches!(begin(), Err((409, _))));
        rt.block_on(next.run(1000, None)).unwrap();
        assert!(client.is_connected());

        let pending = begin().unwrap();
        drop(client);
        assert!(matches!(rt.block_on(pending.run(1000, None)), Err((499, _))));
    }

    #[test]
    fn dual_protocol_v2_and_v1_end_to_end() {
        let srv = Box::new(ErpcServer::new());
        let srv_ptr = (&*srv) as *const ErpcServer as usize;
        *TEST_SRV.lock().unwrap() = Some(srv_ptr);
        assert!(srv.set_pool_thread_num(2, 8));
        assert!(srv.start(0, echo_server_cb as *const () as usize, false));
        let port = srv.bound_port() as i32;
        assert!(port > 0);

        // 1) ERPC 2.0 同步客户端（单帧 + 跨分片大包 + 超时取消）
        let cli_v2 = ErpcClient::new();
        assert!(cli_v2.connect(port, "127.0.0.1", true, 0));
        assert!(cli_v2.is_connected());

        let (st, reply) = cli_v2.send_sync("你好 ERPC 2.0!".as_bytes(), 3000);
        assert_eq!(st, 1);
        assert_eq!(reply.unwrap(), "ECHO:你好 ERPC 2.0!".as_bytes());

        // 跨分片大包（32KB > 8KB 分片）
        let big_req: Vec<u8> = (0..32_768usize).map(|i| (i % 199) as u8).collect();
        let (st_big, reply_big) = cli_v2.send_sync(&big_req, 5000);
        assert_eq!(st_big, 1);
        let mut expect_big = b"ECHO:".to_vec();
        expect_big.extend_from_slice(&big_req);
        assert_eq!(reply_big.unwrap(), expect_big);

        // 同步超时应返回 0 并发送 CANCEL
        let (st_to, _) = cli_v2.send_sync(b"SLEEP", 50);
        assert_eq!(st_to, 0);

        // 2) 原版 ERPC 1.0 (EMSG) 客户端连同一个服务端，验证双协议无缝共存
        let cli_v1 = ErpcClient::new();
        assert!(cli_v1.set_protocol_version(1));
        assert!(cli_v1.connect(port, "127.0.0.1", true, 0));
        let (st1, reply1) = cli_v1.send_sync(b"legacy-v1-request", 3000);
        assert_eq!(st1, 1);
        assert_eq!(reply1.unwrap(), b"ECHO:legacy-v1-request");

        // 校验服务端自动识别两个连接的协议版本（一个是 2，一个是 1）
        let handles = srv.get_all_clients();
        assert_eq!(handles.len(), 2);
        let mut vers: Vec<i32> = handles
            .iter()
            .map(|&h| srv.get_client_protocol_version(h))
            .collect();
        vers.sort_unstable();
        assert_eq!(vers, vec![1, 2]);

        // 3) ERPC 2.0 异步客户端 + 服务端广播推送
        ASYNC_RECV.lock().unwrap().clear();
        ASYNC_DISCONNECTS.store(0, Ordering::SeqCst);
        let cli_async = ErpcClient::new();
        let attempt = cli_async
            .begin_connect(port, "127.0.0.1", false, async_client_cb as *const () as usize)
            .unwrap();
        let rt = tokio_handle();
        rt.block_on(rt.spawn(attempt.run(3000, None))).unwrap().unwrap();
        assert!(cli_async.send_async(b"async-ping"));

        // 等待异步响应到达
        for _ in 0..40 {
            if !ASYNC_RECV.lock().unwrap().is_empty() {
                break;
            }
            std::thread::sleep(Duration::from_millis(25));
        }
        assert!(ASYNC_RECV
            .lock()
            .unwrap()
            .iter()
            .any(|v| v == b"ECHO:async-ping"));

        // 服务端主动广播
        let sent = srv.broadcast(b"SERVER_PUSH", 0);
        assert!(sent >= 1);
        for _ in 0..40 {
            if ASYNC_RECV.lock().unwrap().iter().any(|v| v == b"SERVER_PUSH") {
                break;
            }
            std::thread::sleep(Duration::from_millis(25));
        }
        assert!(ASYNC_RECV
            .lock()
            .unwrap()
            .iter()
            .any(|v| v == b"SERVER_PUSH"));

        cli_v2.disconnect();
        cli_v1.disconnect();
        srv.stop();
        // 等待异步客户端感知服务端关闭
        for _ in 0..40 {
            if ASYNC_DISCONNECTS.load(Ordering::SeqCst) > 0 {
                break;
            }
            std::thread::sleep(Duration::from_millis(25));
        }
        assert!(ASYNC_DISCONNECTS.load(Ordering::SeqCst) >= 1);
        cli_async.disconnect();
        *TEST_SRV.lock().unwrap() = None;
    }
}
