//! 基于 Tokio 异步协程的「保密客户端」实现。
//!
//! - 15 秒超时 RSA 握手（对齐原版 `ClientShankHand`），读写分离 + `spawn_blocking` 串行事件分发。
//! - 支持 0 参和 1 参回调函数签名；断开即时生效（回调内自调断开不会死锁）。

use core::ptr;
use std::collections::HashMap;
use std::sync::atomic::{AtomicI32, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::Duration;

use edk::abi::MDataInf;
use edk::host::AsyncTask;
use tokio::io::AsyncWriteExt;
use tokio::net::TcpStream;
use tokio::sync::{mpsc, Notify};
use tokio::task::JoinHandle;
use tokio::time::{timeout_at, Instant};

use crate::crypto::{validate_rsa_pair, CipherStyle};
use crate::protocol::{
    client_handshake_until, client_pack_data, client_unpack_data, encode_msg_frame,
    next_client_seq, read_wire_frame, WireFrame, CLOSE_FRAME, MAX_FRAME_LEN,
};
use crate::runtime::{
    current_client_event, extract_handle_slot, invoke_client_callback, tokio_handle, ClientEvent,
};

const CONNECT_TIMEOUT: Duration = Duration::from_secs(15);

enum ClientOutbound {
    Data(Vec<u8>),
    CloseGraceful,
}

struct ClientSession {
    tx: mpsc::UnboundedSender<ClientOutbound>,
    read_task: JoinHandle<()>,
}

enum Connection {
    Idle,
    Connecting(Arc<Notify>),
    Active(Arc<ClientSession>),
    Released,
}

struct ClientState {
    connection: Connection,
    keys: Option<(String, String)>,
    style: CipherStyle,
}

pub struct ClientObj {
    pub id: i32,
    state: Mutex<ClientState>,
}

type ConnectError = (i32, &'static str);
const CANCELLED: ConnectError = (499, "连接已取消");
const TIMED_OUT: ConnectError = (408, "连接或握手超时");

struct Attempt {
    host: String,
    port: u16,
    keys: (String, String),
    style: CipherStyle,
    deadline: Option<Instant>,
    cancel: Arc<Notify>,
}

impl Attempt {
    async fn handshake(&self) -> Result<(TcpStream, Vec<u8>), ConnectError> {
        let target = (self.host.as_str(), self.port);
        let deadline = self
            .deadline
            .unwrap_or_else(|| Instant::now() + CONNECT_TIMEOUT);
        let mut stream = timeout_at(deadline, TcpStream::connect(target))
            .await
            .map_err(|_| TIMED_OUT)?
            .map_err(|e| match e.kind() {
                std::io::ErrorKind::TimedOut => TIMED_OUT,
                _ => (503, "无法连接到保密服务器"),
            })?;
        let _ = stream.set_nodelay(true);
        let key = client_handshake_until(
            &mut stream,
            &self.keys.0,
            &self.keys.1,
            self.style,
            self.deadline,
        )
        .await
        .map_err(|e| match e.kind() {
            std::io::ErrorKind::TimedOut => TIMED_OUT,
            _ => (502, "保密服务器握手失败"),
        })?;
        Ok((stream, key))
    }
}

impl ClientObj {
    fn new(id: i32) -> Self {
        Self {
            id,
            state: Mutex::new(ClientState {
                connection: Connection::Idle,
                keys: None,
                style: CipherStyle::Des,
            }),
        }
    }

    pub fn set_public_key(&self, pub_key: &str, modulus: &str) -> bool {
        let mut state = self.state.lock().unwrap();
        if !matches!(state.connection, Connection::Idle) || !validate_rsa_pair(pub_key, modulus) {
            return false;
        }
        state.keys = Some((pub_key.trim().to_string(), modulus.trim().to_string()));
        true
    }

    pub fn set_encrypt_style(&self, style: i32) {
        let mut state = self.state.lock().unwrap();
        if matches!(state.connection, Connection::Idle) {
            state.style = CipherStyle::from_i32(style);
        }
    }

    // 发起命令时先登记，确保协程尚未调度时调用“断开”也能取消它。
    fn begin_connect(
        &self,
        host: &str,
        port: i32,
        timeout_ms: i32,
    ) -> Result<Attempt, ConnectError> {
        let host = host.trim();
        if host.is_empty() || !(1..=65535).contains(&port) {
            return Err((400, "服务器地址或端口无效"));
        }
        let mut state = self.state.lock().unwrap();
        match state.connection {
            Connection::Idle => {}
            Connection::Released => return Err(CANCELLED),
            _ => return Err((409, "客户端正在连接或已连接")),
        }
        let keys = state.keys.clone().ok_or((400, "请先设置连接公钥"))?;
        let cancel = Arc::new(Notify::new());
        state.connection = Connection::Connecting(cancel.clone());
        Ok(Attempt {
            host: host.to_owned(),
            port: port as u16,
            keys,
            style: state.style,
            deadline: (timeout_ms > 0)
                .then(|| Instant::now() + Duration::from_millis(timeout_ms as u64)),
            cancel,
        })
    }

    pub fn connect(&self, host: &str, port: i32, callback: usize, user_param: Option<i32>) -> bool {
        let Ok(attempt) = self.begin_connect(host, port, 0) else {
            return false;
        };
        tokio_handle()
            .block_on(self.finish_connect(attempt, callback, user_param, None))
            .is_ok()
    }

    pub(crate) fn connect_async(
        self: Arc<Self>,
        host: &str,
        port: i32,
        callback: usize,
        user_param: Option<i32>,
        timeout_ms: i32,
        task: AsyncTask,
    ) {
        let attempt = match self.begin_connect(host, port, timeout_ms) {
            Ok(a) => a,
            Err((code, message)) => return task.fail(code, message),
        };
        tokio_handle().spawn(async move {
            match self
                .finish_connect(attempt, callback, user_param, Some(&task))
                .await
            {
                Ok(()) => task.complete_bool(true),
                Err((code, message)) => task.fail(code, message),
            }
        });
    }

    async fn finish_connect(
        &self,
        attempt: Attempt,
        callback: usize,
        user_param: Option<i32>,
        task: Option<&AsyncTask>,
    ) -> Result<(), ConnectError> {
        let result = tokio::select! {
            biased;
            _ = attempt.cancel.notified() => Err(CANCELLED),
            _ = async {
                while !task.is_some_and(AsyncTask::is_done) {
                    tokio::time::sleep(Duration::from_millis(50)).await;
                }
            }, if task.is_some() => Err(CANCELLED),
            result = attempt.handshake() => result,
        };

        let mut state = self.state.lock().unwrap();
        // 旧握手即便晚于重连完成，也不得发布会话或清除新连接。
        if !matches!(&state.connection, Connection::Connecting(c) if Arc::ptr_eq(c, &attempt.cancel))
        {
            return Err(CANCELLED);
        }
        state.connection = Connection::Idle;
        let (stream, session_key) = result?;
        if task.is_some_and(AsyncTask::is_done) {
            return Err(CANCELLED);
        }
        state.connection = Connection::Active(self.start_session(
            stream,
            session_key,
            attempt.style,
            callback,
            user_param,
        ));
        Ok(())
    }

    fn start_session(
        &self,
        stream: TcpStream,
        session_key: Vec<u8>,
        style: CipherStyle,
        callback: usize,
        user_param: Option<i32>,
    ) -> Arc<ClientSession> {
        let rt = tokio_handle();
        let (mut rd, mut wr) = stream.into_split();
        let (out_tx, mut out_rx) = mpsc::unbounded_channel::<ClientOutbound>();
        let (ev_tx, mut ev_rx) = mpsc::unbounded_channel::<ClientEvent>();

        // 异步写协程（C -> S：含 4 字节递增序号 + MD5 + DES/RC4）
        let wr_key = session_key.clone();
        rt.spawn(async move {
            let mut seq = 1i32;
            while let Some(cmd) = out_rx.recv().await {
                match cmd {
                    ClientOutbound::Data(payload) => {
                        let s = next_client_seq(&mut seq);
                        let cipher = client_pack_data(s, &payload, &wr_key, style);
                        let frame = encode_msg_frame(&cipher);
                        if wr.write_all(&frame).await.is_err() || wr.flush().await.is_err() {
                            break;
                        }
                    }
                    ClientOutbound::CloseGraceful => {
                        let _ = wr.write_all(CLOSE_FRAME).await;
                        let _ = wr.flush().await;
                        let _ = wr.shutdown().await;
                        break;
                    }
                }
            }
        });

        let tx = out_tx.clone();
        let read_task = rt.spawn(async move {
            while let Ok(WireFrame::Msg(cipher)) = read_wire_frame(&mut rd, MAX_FRAME_LEN).await {
                if let Some(plain) = client_unpack_data(&cipher, &session_key, style) {
                    let _ = ev_tx.send(ClientEvent {
                        msg_code: 2,
                        payload: plain,
                    });
                }
            }
            let _ = out_tx.send(ClientOutbound::CloseGraceful);
            let _ = ev_tx.send(ClientEvent {
                msg_code: 1,
                payload: Vec::new(),
            });
        });

        let session = Arc::new(ClientSession { tx, read_task });
        let client_id = self.id;
        let current = Arc::clone(&session);
        rt.spawn_blocking(move || {
            while let Some(ev) = ev_rx.blocking_recv() {
                let Some(client) = lookup_client(client_id) else { break };
                let matches_session = |state: &ClientState| {
                    matches!(&state.connection, Connection::Active(s) if Arc::ptr_eq(s, &current))
                };
                // 会话挂载后才可回调。执行用户代码期间不持锁，允许回调内断开。
                if !matches_session(&client.state.lock().unwrap()) {
                    break;
                }
                let is_disconnect = ev.msg_code == 1;
                invoke_client_callback(client_id, callback, user_param, ev);
                if is_disconnect {
                    let mut state = client.state.lock().unwrap();
                    if matches_session(&state) {
                        state.connection = Connection::Idle;
                    }
                    break;
                }
            }
        });
        session
    }

    pub fn disconnect(&self) {
        self.close(false);
    }

    fn close(&self, release: bool) {
        let mut state = self.state.lock().unwrap();
        if matches!(state.connection, Connection::Released) {
            return;
        }
        let next = if release {
            Connection::Released
        } else {
            Connection::Idle
        };
        match std::mem::replace(&mut state.connection, next) {
            Connection::Connecting(cancel) => cancel.notify_one(),
            Connection::Active(session) => {
                session.read_task.abort();
                let _ = session.tx.send(ClientOutbound::CloseGraceful);
            }
            _ => {}
        }
    }

    pub fn send_data(&self, payload: Vec<u8>) -> bool {
        let state = self.state.lock().unwrap();
        match &state.connection {
            Connection::Active(session) if !payload.is_empty() => {
                session.tx.send(ClientOutbound::Data(payload)).is_ok()
            }
            _ => false,
        }
    }

    pub fn get_msg_code(&self) -> i32 {
        // 允许在断开回调（msg_code == 1）期间读取消息代码
        current_client_event(self.id)
            .map(|e| e.msg_code)
            .unwrap_or(-1)
    }

    pub fn get_msg_data(&self) -> Option<Vec<u8>> {
        let ev = current_client_event(self.id)?;
        if ev.msg_code == 2 {
            Some(ev.payload.clone())
        } else {
            None
        }
    }
}

// ============================================================================
// 全局客户端句柄注册表（32 位不透明 ID -> Arc<ClientObj>）
// ============================================================================

static NEXT_CLIENT_ID: AtomicI32 = AtomicI32::new(1);
static CLIENTS: OnceLock<RwLock<HashMap<i32, Arc<ClientObj>>>> = OnceLock::new();

fn client_map() -> &'static RwLock<HashMap<i32, Arc<ClientObj>>> {
    CLIENTS.get_or_init(|| RwLock::new(HashMap::new()))
}

fn alloc_client_id() -> i32 {
    loop {
        let id = NEXT_CLIENT_ID.fetch_add(1, Ordering::Relaxed);
        if id > 0 {
            return id;
        }
        let _ = NEXT_CLIENT_ID.compare_exchange(
            id.wrapping_add(1),
            1,
            Ordering::Relaxed,
            Ordering::Relaxed,
        );
    }
}

pub fn create_client_obj() -> Arc<ClientObj> {
    let id = alloc_client_id();
    let obj = Arc::new(ClientObj::new(id));
    if let Ok(mut m) = client_map().write() {
        m.insert(id, Arc::clone(&obj));
    }
    obj
}

pub fn lookup_client(id: i32) -> Option<Arc<ClientObj>> {
    if id <= 0 {
        return None;
    }
    client_map().read().ok().and_then(|m| m.get(&id).cloned())
}

pub fn remove_client(id: i32) {
    if id <= 0 {
        return;
    }
    if let Some(obj) = client_map().write().ok().and_then(|mut m| m.remove(&id)) {
        obj.close(true);
    }
}

pub unsafe fn init_client_slot(args: &[MDataInf]) {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return;
    }
    let obj = create_client_obj();
    ptr::write_unaligned(slot, obj.id);
}

pub unsafe fn borrow_client_or_init(args: &[MDataInf]) -> Option<Arc<ClientObj>> {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return None;
    }
    let id = ptr::read_unaligned(slot);
    if let Some(existing) = lookup_client(id) {
        return Some(existing);
    }
    let obj = create_client_obj();
    ptr::write_unaligned(slot, obj.id);
    Some(obj)
}

pub unsafe fn borrow_client(args: &[MDataInf]) -> Option<Arc<ClientObj>> {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return None;
    }
    lookup_client(ptr::read_unaligned(slot))
}

pub unsafe fn release_client_slot(args: &[MDataInf]) {
    let slot = extract_handle_slot(args);
    if slot.is_null() {
        return;
    }
    let id = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, 0);
    remove_client(id);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn connection_lifetime() {
        let client = create_client_obj();
        let listener = std::net::TcpListener::bind(("127.0.0.1", 0)).unwrap();
        let port = i32::from(listener.local_addr().unwrap().port());
        let begin = || client.begin_connect("127.0.0.1", port, 200);
        assert!(matches!(begin(), Err((400, _))));
        assert!(client.set_public_key("10001", "FFFF"));
        let first = begin().unwrap();
        assert!(matches!(begin(), Err((409, _))));
        client.disconnect();
        let second = begin().unwrap();
        tokio_handle().block_on(async {
            assert_eq!(
                client.finish_connect(first, 0, None, None).await,
                Err(CANCELLED)
            );
            assert!(matches!(begin(), Err((409, _))));
            // 接受 TCP 连接但不回复握手，验证总时限包含握手过程。
            assert_eq!(
                client.finish_connect(second, 0, None, None).await,
                Err(TIMED_OUT)
            );
            let last = begin().unwrap();
            remove_client(client.id);
            assert_eq!(
                client.finish_connect(last, 0, None, None).await,
                Err(CANCELLED)
            );
            assert!(matches!(begin(), Err(CANCELLED)));
        });
    }
}
