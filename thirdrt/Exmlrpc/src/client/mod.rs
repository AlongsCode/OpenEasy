//! 基于 Tokio 的跨平台高性能远程客户端（默认 ERPC 2.0，可选切 1.0 兼容老服务端）。

mod session_io;

use core::ffi::c_void;
use core::ptr;
use std::sync::atomic::{AtomicI32, AtomicU8, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use edk::abi::MDataInf;
use edk::host::AsyncTask;
use serde_json::{json, Value};
use tokio::sync::oneshot;

#[cfg(test)]
use tokio::net::TcpStream;

use self::session_io::{
    complete_rpc_error, ClientLink, ClientSession, ConnectAttempt, ConnectError, PendingWaiter,
    RpcTaskWaiter,
};
use crate::protocol::*;
use crate::runtime::{extract_obj_slot, tokio_handle};
use crate::tls::ClientTlsState;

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

    pub(super) fn set_last_error_shared(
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

    /// 非阻塞协程发送原始请求（文本/字节集），返回 krnln 异步任务句柄。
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

    /// 非阻塞协程调用声明式 `@eRPC方法`，返回原生 `JSON`，远端错误自动通过 `AsyncVTable::complete_error` 传播。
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
        // 等待异步客户端收到服务端关闭通知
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
