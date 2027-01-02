//! 纯 Rust 全双工异步 NATS 连接传输层、STARTTLS/TLS 握手、多路复用会话与自动重连任务。

use std::collections::VecDeque;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, RwLock};
use std::time::Duration;

use bytes::{Bytes, BytesMut};
use dashmap::DashMap;
use rustls::pki_types::ServerName;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWriteExt, BufReader};
use tokio::net::TcpStream;
use tokio::sync::{mpsc, oneshot, watch, Notify};
use tokio::time::timeout;
use tokio_rustls::TlsConnector;
use uuid::Uuid;

use crate::protocol::{
    encode_connect, encode_hpub, encode_ping, encode_pong, encode_pub, encode_sub, encode_unsub,
    read_server_op, validate_subject, EmqError, NatsConfig, NatsHeaders, NatsMessage,
    ServerEndpoint, ServerInfo, ServerOp,
};
use super::NatsIoStream;
use crate::types::{build_tls_client_config, tokio_handle};

const INBOX_SID: u64 = 1;
const KEEPALIVE_INTERVAL_SECS: u64 = 30;

/// 逐字节读取单行（仅在 STARTTLS 升级前读取首条 `INFO` 行使用，确保绝不超读后续 TLS 握手字节）。
async fn read_unbuffered_line<R: AsyncRead + Unpin>(stream: &mut R) -> Result<String, EmqError> {
    let mut buf = Vec::with_capacity(256);
    let mut b = [0u8; 1];
    loop {
        let n = stream
            .read(&mut b)
            .await
            .map_err(|e| EmqError::io(format!("读取 NATS 握手行失败: {e}")))?;
        if n == 0 {
            return Err(EmqError::io("NATS 握手期间连接被远端关闭"));
        }
        buf.push(b[0]);
        if buf.len() > 64 * 1024 {
            return Err(EmqError::protocol("NATS INFO 握手行超出安全长度上限"));
        }
        if b[0] == b'\n' {
            break;
        }
    }
    if buf.ends_with(b"\r\n") {
        buf.truncate(buf.len() - 2);
    } else if buf.ends_with(b"\n") {
        buf.truncate(buf.len() - 1);
    }
    Ok(String::from_utf8_lossy(&buf).into_owned())
}

fn parse_info_line(line: &str) -> Result<ServerInfo, EmqError> {
    let trimmed = line.trim();
    let (op, rest) = trimmed
        .split_once(|c: char| c.is_ascii_whitespace())
        .ok_or_else(|| EmqError::protocol(format!("期望 NATS INFO 帧，收到: {trimmed}")))?;
    if !op.eq_ignore_ascii_case("INFO") {
        if op.eq_ignore_ascii_case("-ERR") {
            let msg = rest.trim().trim_matches('\'').trim_matches('"');
            return Err(EmqError::server(format!("NATS 服务端拒绝连接: {msg}")));
        }
        return Err(EmqError::protocol(format!("期望 NATS INFO 帧，收到: {trimmed}")));
    }
    ServerInfo::from_json_str(rest.trim())
}

async fn connect_single_endpoint(
    cfg: &NatsConfig,
    ep: &ServerEndpoint,
) -> Result<(NatsIoStream, ServerInfo), EmqError> {
    let dur = cfg.timeout();
    let addr = if ep.host.contains(':') && !ep.host.starts_with('[') {
        format!("[{}]:{}", ep.host, ep.port)
    } else {
        format!("{}:{}", ep.host, ep.port)
    };

    let tcp = timeout(dur, TcpStream::connect(&addr))
        .await
        .map_err(|_| EmqError::timeout(format!("连接 NATS ({addr}) 超时")))?
        .map_err(|e| EmqError::io(format!("连接 NATS ({addr}) 失败: {e}")))?;
    let _ = tcp.set_nodelay(true);

    let (mut stream, info, tls_active) = if ep.tls && cfg.tls_first {
        let tls_cfg = build_tls_client_config(cfg)?;
        let sni = ServerName::try_from(ep.host.clone())
            .map_err(|_| EmqError::invalid(format!("无效的 TLS 主机名: {}", ep.host)))?;
        let connector = TlsConnector::from(tls_cfg);
        let mut tls_stream = timeout(dur, connector.connect(sni, tcp))
            .await
            .map_err(|_| EmqError::timeout(format!("NATS TLS 握手 ({addr}) 超时")))?
            .map_err(|e| EmqError::io(format!("NATS TLS 握手 ({addr}) 失败: {e}")))?;
        let line = timeout(dur, read_unbuffered_line(&mut tls_stream))
            .await
            .map_err(|_| EmqError::timeout("等待 NATS INFO 握手超时"))??;
        let info = parse_info_line(&line)?;
        (NatsIoStream::Tls(Box::new(tls_stream)), info, true)
    } else {
        let mut tcp = tcp;
        let line = timeout(dur, read_unbuffered_line(&mut tcp))
            .await
            .map_err(|_| EmqError::timeout("等待 NATS INFO 握手超时"))??;
        let info = parse_info_line(&line)?;
        if ep.tls || info.tls_required {
            let tls_cfg = build_tls_client_config(cfg)?;
            let sni = ServerName::try_from(ep.host.clone())
                .map_err(|_| EmqError::invalid(format!("无效的 TLS 主机名: {}", ep.host)))?;
            let connector = TlsConnector::from(tls_cfg);
            let tls_stream = timeout(dur, connector.connect(sni, tcp))
                .await
                .map_err(|_| EmqError::timeout(format!("NATS STARTTLS 握手 ({addr}) 超时")))?
                .map_err(|e| EmqError::io(format!("NATS STARTTLS 握手 ({addr}) 失败: {e}")))?;
            (NatsIoStream::Tls(Box::new(tls_stream)), info, true)
        } else {
            (NatsIoStream::Plain(tcp), info, false)
        }
    };

    // Send CONNECT + PING to verify auth and protocol handshake
    let mut handshake = BytesMut::with_capacity(256);
    encode_connect(cfg, ep, tls_active, &mut handshake);
    encode_ping(&mut handshake);
    timeout(dur, async {
        stream
            .write_all(&handshake)
            .await
            .map_err(|e| EmqError::io(format!("发送 NATS CONNECT 失败: {e}")))?;
        stream
            .flush()
            .await
            .map_err(|e| EmqError::io(format!("刷新 NATS CONNECT 失败: {e}")))
    })
    .await
    .map_err(|_| EmqError::timeout("发送 NATS CONNECT 握手超时"))??;

    // Wait for PONG (replying to any server PING or failing immediately on -ERR)
    let mut rd = BufReader::with_capacity(8 * 1024, &mut stream);
    loop {
        let op = timeout(dur, read_server_op(&mut rd))
            .await
            .map_err(|_| EmqError::timeout("等待 NATS CONNECT 确认 (PONG) 超时"))??;
        match op {
            ServerOp::Pong => break,
            ServerOp::Ok | ServerOp::Info(_) => continue,
            ServerOp::Ping => {
                let mut p = BytesMut::with_capacity(8);
                encode_pong(&mut p);
                timeout(dur, rd.get_mut().write_all(&p))
                    .await
                    .map_err(|_| EmqError::timeout("回复握手 PING 超时"))?
                    .map_err(|e| EmqError::io(format!("回复握手 PING 失败: {e}")))?;
                let _ = rd.get_mut().flush().await;
            }
            ServerOp::Err(msg) => {
                return Err(EmqError::server(format!("NATS 认证或握手失败: {msg}")));
            }
            ServerOp::Msg(_) => continue,
        }
    }
    drop(rd);

    Ok((stream, info))
}

async fn connect_any_endpoint(
    cfg: &NatsConfig,
    start_idx: usize,
) -> Result<(NatsIoStream, ServerInfo, usize), EmqError> {
    let n = cfg.servers.len();
    let mut last_err = EmqError::io("未配置任何 NATS 服务器");
    for offset in 0..n {
        let idx = (start_idx + offset) % n;
        match connect_single_endpoint(cfg, &cfg.servers[idx]).await {
            Ok((s, info)) => return Ok((s, info, idx)),
            Err(e) => last_err = e,
        }
    }
    Err(last_err)
}

// ============================================================================
// 2. Full-Duplex Multiplexed NatsSession with Auto-Reconnect
// ============================================================================

struct SubRegistration {
    subject: String,
    queue_group: Option<String>,
    tx: mpsc::UnboundedSender<NatsMessage>,
    remaining: Option<u64>,
}

enum SessionCmd {
    Write(Bytes),
    Ping(oneshot::Sender<Result<(), EmqError>>),
}

enum ReaderEvent {
    SendPong,
    GotPong,
    ServerErr(String),
}

pub struct NatsSession {
    cfg: NatsConfig,
    cmd_tx: mpsc::UnboundedSender<SessionCmd>,
    subscriptions: Arc<DashMap<u64, SubRegistration>>,
    inbox_prefix: String,
    pending_requests: Arc<DashMap<String, oneshot::Sender<NatsMessage>>>,
    connected: Arc<AtomicBool>,
    closed: Arc<AtomicBool>,
    server_info: Arc<RwLock<Option<ServerInfo>>>,
    next_sid: AtomicU64,
    next_req_id: AtomicU64,
    stop_tx: watch::Sender<bool>,
    reconnect_notify: Arc<Notify>,
}

impl NatsSession {
    pub async fn connect(cfg: NatsConfig) -> Result<Arc<Self>, EmqError> {
        let (mut stream, info, used_idx) = connect_any_endpoint(&cfg, 0).await?;

        let inbox_prefix = format!("_INBOX.{}", Uuid::new_v4().simple());
        let inbox_wild = format!("{inbox_prefix}.*");

        // Subscribe shared wildcard inbox immediately on the initial connection
        let mut init_sub = BytesMut::with_capacity(96);
        encode_sub(&inbox_wild, None, INBOX_SID, &mut init_sub)?;
        timeout(cfg.timeout(), async {
            stream
                .write_all(&init_sub)
                .await
                .map_err(|e| EmqError::io(format!("订阅收件箱失败: {e}")))?;
            stream
                .flush()
                .await
                .map_err(|e| EmqError::io(format!("刷新收件箱订阅失败: {e}")))
        })
        .await
        .map_err(|_| EmqError::timeout("订阅收件箱超时"))??;

        let (cmd_tx, cmd_rx) = mpsc::unbounded_channel::<SessionCmd>();
        let (stop_tx, stop_rx) = watch::channel(false);
        let subscriptions = Arc::new(DashMap::new());
        let pending_requests = Arc::new(DashMap::new());
        let connected = Arc::new(AtomicBool::new(true));
        let closed = Arc::new(AtomicBool::new(false));
        let server_info = Arc::new(RwLock::new(Some(info)));
        let reconnect_notify = Arc::new(Notify::new());

        let session = Arc::new(Self {
            cfg: cfg.clone(),
            cmd_tx,
            subscriptions: Arc::clone(&subscriptions),
            inbox_prefix,
            pending_requests: Arc::clone(&pending_requests),
            connected: Arc::clone(&connected),
            closed: Arc::clone(&closed),
            server_info: Arc::clone(&server_info),
            next_sid: AtomicU64::new(INBOX_SID + 1),
            next_req_id: AtomicU64::new(1),
            stop_tx,
            reconnect_notify: Arc::clone(&reconnect_notify),
        });

        let ctx = LoopCtx {
            cfg,
            inbox_wild,
            subscriptions,
            pending_requests,
            connected,
            closed,
            server_info,
            reconnect_notify,
        };
        tokio_handle().spawn(run_session_supervisor(
            stream,
            used_idx,
            cmd_rx,
            stop_rx,
            ctx,
        ));

        Ok(session)
    }

    pub fn config(&self) -> &NatsConfig {
        &self.cfg
    }

    pub fn is_connected(&self) -> bool {
        !self.closed.load(Ordering::Acquire) && self.connected.load(Ordering::Acquire)
    }

    pub fn is_closed(&self) -> bool {
        self.closed.load(Ordering::Acquire)
    }

    pub fn server_info(&self) -> Option<ServerInfo> {
        self.server_info
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    pub fn close(&self) {
        if !self.closed.swap(true, Ordering::AcqRel) {
            self.connected.store(false, Ordering::Release);
            let _ = self.stop_tx.send(true);
            self.subscriptions.clear();
            self.pending_requests.clear();
            self.reconnect_notify.notify_waiters();
        }
    }

    async fn wait_until_connected(&self, max_wait: Duration) -> Result<(), EmqError> {
        if self.is_closed() {
            return Err(EmqError::not_connected());
        }
        if self.connected.load(Ordering::Acquire) {
            return Ok(());
        }
        if !self.cfg.auto_reconnect {
            return Err(EmqError::not_connected());
        }
        let deadline = tokio::time::Instant::now() + max_wait;
        while !self.connected.load(Ordering::Acquire) {
            if self.is_closed() {
                return Err(EmqError::not_connected());
            }
            let rem = deadline.saturating_duration_since(tokio::time::Instant::now());
            if rem.is_zero() {
                return Err(EmqError::timeout("等待 NATS 自动重连恢复超时"));
            }
            let notified = self.reconnect_notify.notified();
            if self.connected.load(Ordering::Acquire) {
                return Ok(());
            }
            let _ = timeout(rem, notified).await;
        }
        Ok(())
    }

    fn enqueue_raw(&self, frame: Bytes) -> Result<(), EmqError> {
        if self.is_closed() {
            return Err(EmqError::not_connected());
        }
        self.cmd_tx
            .send(SessionCmd::Write(frame))
            .map_err(|_| EmqError::not_connected())
    }

    pub async fn ping(&self, custom_timeout: Option<Duration>) -> Result<(), EmqError> {
        let dur = custom_timeout.unwrap_or_else(|| self.cfg.timeout());
        self.wait_until_connected(dur).await?;
        let (tx, rx) = oneshot::channel();
        self.cmd_tx
            .send(SessionCmd::Ping(tx))
            .map_err(|_| EmqError::not_connected())?;
        timeout(dur, rx)
            .await
            .map_err(|_| EmqError::timeout("NATS 心跳 (PING/PONG) 超时"))?
            .map_err(|_| EmqError::io("NATS 连接已断开"))?
    }

    pub async fn publish(
        &self,
        subject: &str,
        reply_to: Option<&str>,
        headers: Option<&NatsHeaders>,
        payload: &[u8],
    ) -> Result<(), EmqError> {
        self.wait_until_connected(self.cfg.timeout()).await?;
        let mut buf = BytesMut::with_capacity(64 + subject.len() + payload.len());
        match headers {
            Some(h) if !h.is_empty() => encode_hpub(subject, reply_to, h, payload, &mut buf)?,
            _ => encode_pub(subject, reply_to, payload, &mut buf)?,
        }
        self.enqueue_raw(buf.freeze())
    }

    pub async fn subscribe(
        &self,
        subject: &str,
        queue_group: Option<&str>,
    ) -> Result<(u64, mpsc::UnboundedReceiver<NatsMessage>), EmqError> {
        validate_subject(subject)?;
        self.wait_until_connected(self.cfg.timeout()).await?;
        let sid = self.next_sid.fetch_add(1, Ordering::Relaxed);
        let (tx, rx) = mpsc::unbounded_channel();
        self.subscriptions.insert(
            sid,
            SubRegistration {
                subject: subject.to_string(),
                queue_group: queue_group.map(ToString::to_string),
                tx,
                remaining: None,
            },
        );

        let mut buf = BytesMut::with_capacity(64 + subject.len());
        if let Err(e) = encode_sub(subject, queue_group, sid, &mut buf) {
            self.subscriptions.remove(&sid);
            return Err(e);
        }
        if let Err(e) = self.enqueue_raw(buf.freeze()) {
            self.subscriptions.remove(&sid);
            return Err(e);
        }
        // Flush with PING/PONG so the subscription is active on the server before returning!
        self.ping(None).await?;
        Ok((sid, rx))
    }

    pub async fn unsubscribe(&self, sid: u64, max_msgs: Option<u64>) -> Result<(), EmqError> {
        if self.is_closed() {
            self.subscriptions.remove(&sid);
            return Ok(());
        }
        match max_msgs {
            Some(m) if m > 0 => {
                if let Some(mut entry) = self.subscriptions.get_mut(&sid) {
                    entry.remaining = Some(m);
                }
            }
            _ => {
                self.subscriptions.remove(&sid);
            }
        }
        let mut buf = BytesMut::with_capacity(32);
        encode_unsub(sid, max_msgs, &mut buf);
        self.enqueue_raw(buf.freeze())
    }

    /// 底层 Inbox 请求-回复（保留 `HMSG` 状态头，供 Core `请求` 与 JetStream API/Pull 共用）。
    pub async fn request_raw(
        &self,
        subject: &str,
        headers: Option<&NatsHeaders>,
        payload: &[u8],
        custom_timeout: Option<Duration>,
    ) -> Result<NatsMessage, EmqError> {
        validate_subject(subject)?;
        let dur = custom_timeout.unwrap_or_else(|| self.cfg.timeout());
        self.wait_until_connected(dur).await?;

        let req_id = self.next_req_id.fetch_add(1, Ordering::Relaxed);
        let inbox = format!("{}.{}", self.inbox_prefix, req_id);
        let (tx, rx) = oneshot::channel();
        self.pending_requests.insert(inbox.clone(), tx);

        let mut buf = BytesMut::with_capacity(96 + subject.len() + payload.len());
        let enc_res = match headers {
            Some(h) if !h.is_empty() => encode_hpub(subject, Some(&inbox), h, payload, &mut buf),
            _ => encode_pub(subject, Some(&inbox), payload, &mut buf),
        };
        if let Err(e) = enc_res {
            self.pending_requests.remove(&inbox);
            return Err(e);
        }
        if let Err(e) = self.enqueue_raw(buf.freeze()) {
            self.pending_requests.remove(&inbox);
            return Err(e);
        }

        match timeout(dur, rx).await {
            Ok(Ok(msg)) => Ok(msg),
            Ok(Err(_)) => {
                self.pending_requests.remove(&inbox);
                Err(EmqError::io("请求等待期间连接断开"))
            }
            Err(_) => {
                self.pending_requests.remove(&inbox);
                Err(EmqError::timeout(format!("请求主题「{subject}」超时")))
            }
        }
    }

    /// Core NATS 请求-回复（将 503 No Responders 转换为明确错误）。
    pub async fn request(
        &self,
        subject: &str,
        headers: Option<&NatsHeaders>,
        payload: &[u8],
        custom_timeout: Option<Duration>,
    ) -> Result<NatsMessage, EmqError> {
        let msg = self
            .request_raw(subject, headers, payload, custom_timeout)
            .await?;
        if msg.headers.status == Some(503) {
            return Err(EmqError::no_responders(subject));
        }
        Ok(msg)
    }

    /// JetStream Pull 专用单次订阅请求（`SUB <pull_inbox> <sid>` + `UNSUB <sid> 1` + `PUB <subject> <pull_inbox>`）。
    ///
    /// 真实 `nats-server` JetStream 拉取投递时会将 `MSG`/`HMSG` 的主题设为原始流主题而非收件箱主题，
    /// 因此按独立 `sid` 路由可 100% 兼容真实 JetStream 并完整保留原始 `subject`。
    pub async fn request_pull(
        &self,
        subject: &str,
        payload: &[u8],
        custom_timeout: Option<Duration>,
    ) -> Result<NatsMessage, EmqError> {
        validate_subject(subject)?;
        let dur = custom_timeout.unwrap_or_else(|| self.cfg.timeout());
        self.wait_until_connected(dur).await?;

        let sid = self.next_sid.fetch_add(1, Ordering::Relaxed);
        // 4 段主题，避免与 3 段通配符共享收件箱 `_INBOX.<uuid>.*` 重叠
        let pull_inbox = format!("{}.js.{}", self.inbox_prefix, sid);
        let (tx, mut rx) = mpsc::unbounded_channel();
        self.subscriptions.insert(
            sid,
            SubRegistration {
                subject: pull_inbox.clone(),
                queue_group: None,
                tx,
                remaining: Some(1),
            },
        );

        let mut buf = BytesMut::with_capacity(160 + subject.len() + payload.len());
        let enc_res = encode_sub(&pull_inbox, None, sid, &mut buf).and_then(|()| {
            encode_unsub(sid, Some(1), &mut buf);
            encode_pub(subject, Some(&pull_inbox), payload, &mut buf)
        });
        if let Err(e) = enc_res {
            self.subscriptions.remove(&sid);
            return Err(e);
        }
        if let Err(e) = self.enqueue_raw(buf.freeze()) {
            self.subscriptions.remove(&sid);
            return Err(e);
        }

        match timeout(dur, rx.recv()).await {
            Ok(Some(msg)) => {
                self.subscriptions.remove(&sid);
                Ok(msg)
            }
            Ok(None) => {
                self.subscriptions.remove(&sid);
                Err(EmqError::io("拉取消息等待期间连接断开"))
            }
            Err(_) => {
                self.subscriptions.remove(&sid);
                let _ = self.unsubscribe(sid, None).await;
                Err(EmqError::timeout(format!("拉取消息 ({subject}) 超时")))
            }
        }
    }
}

struct LoopCtx {
    cfg: NatsConfig,
    inbox_wild: String,
    subscriptions: Arc<DashMap<u64, SubRegistration>>,
    pending_requests: Arc<DashMap<String, oneshot::Sender<NatsMessage>>>,
    connected: Arc<AtomicBool>,
    closed: Arc<AtomicBool>,
    server_info: Arc<RwLock<Option<ServerInfo>>>,
    reconnect_notify: Arc<Notify>,
}

async fn run_session_supervisor(
    initial_stream: NatsIoStream,
    mut current_idx: usize,
    mut cmd_rx: mpsc::UnboundedReceiver<SessionCmd>,
    mut stop_rx: watch::Receiver<bool>,
    ctx: LoopCtx,
) {
    let mut active_stream = Some(initial_stream);
    let mut reconnect_attempts = 0usize;

    loop {
        if *stop_rx.borrow() || ctx.closed.load(Ordering::Acquire) {
            break;
        }

        let stream = match active_stream.take() {
            Some(s) => s,
            None => {
                if !ctx.cfg.auto_reconnect {
                    break;
                }
                if let Some(max) = ctx.cfg.max_reconnects {
                    if reconnect_attempts >= max {
                        break;
                    }
                }
                let backoff_ms = (100u64 << reconnect_attempts.min(5)).min(2_000);
                tokio::select! {
                    _ = stop_rx.changed() => {
                        if *stop_rx.borrow() {
                            break;
                        }
                    }
                    _ = tokio::time::sleep(Duration::from_millis(backoff_ms)) => {}
                }
                if *stop_rx.borrow() || ctx.closed.load(Ordering::Acquire) {
                    break;
                }
                let next_idx = (current_idx + 1) % ctx.cfg.servers.len();
                match connect_any_endpoint(&ctx.cfg, next_idx).await {
                    Ok((mut s, info, used_idx)) => {
                        current_idx = used_idx;
                        // Re-subscribe inbox + all user subscriptions before exposing connection
                        let mut resub = BytesMut::with_capacity(256);
                        let _ = encode_sub(&ctx.inbox_wild, None, INBOX_SID, &mut resub);
                        for entry in ctx.subscriptions.iter() {
                            let sid = *entry.key();
                            let sub = entry.value();
                            let _ = encode_sub(
                                &sub.subject,
                                sub.queue_group.as_deref(),
                                sid,
                                &mut resub,
                            );
                        }
                        let write_ok = timeout(ctx.cfg.timeout(), async {
                            s.write_all(&resub).await?;
                            s.flush().await
                        })
                        .await;
                        if !matches!(write_ok, Ok(Ok(()))) {
                            reconnect_attempts = reconnect_attempts.saturating_add(1);
                            continue;
                        }
                        *ctx.server_info.write().unwrap_or_else(|e| e.into_inner()) = Some(info);
                        reconnect_attempts = 0;
                        ctx.connected.store(true, Ordering::Release);
                        ctx.reconnect_notify.notify_waiters();
                        s
                    }
                    Err(_) => {
                        reconnect_attempts = reconnect_attempts.saturating_add(1);
                        continue;
                    }
                }
            }
        };

        // Run dedicated Reader + Writer pair for this active TCP/TLS connection
        let (rd_half, mut wr_half) = tokio::io::split(stream);
        let (ev_tx, mut ev_rx) = mpsc::unbounded_channel::<ReaderEvent>();
        let (conn_dead_tx, mut conn_dead_rx) = watch::channel(false);

        let subs_r = Arc::clone(&ctx.subscriptions);
        let reqs_r = Arc::clone(&ctx.pending_requests);
        let info_r = Arc::clone(&ctx.server_info);
        let dead_tx_r = conn_dead_tx.clone();
        let reader_handle = tokio::spawn(async move {
            let mut reader = BufReader::with_capacity(16 * 1024, rd_half);
            loop {
                match read_server_op(&mut reader).await {
                    Ok(ServerOp::Msg(msg)) => {
                        let msg_sid = msg.sid;
                        if msg_sid == INBOX_SID {
                            if let Some((_, tx)) = reqs_r.remove(&msg.subject) {
                                let _ = tx.send(msg);
                            }
                        } else {
                            let mut remove_sid = false;
                            if let Some(mut entry) = subs_r.get_mut(&msg_sid) {
                                if entry.tx.send(msg).is_err() {
                                    remove_sid = true;
                                } else if let Some(ref mut rem) = entry.remaining {
                                    *rem = rem.saturating_sub(1);
                                    if *rem == 0 {
                                        remove_sid = true;
                                    }
                                }
                            }
                            if remove_sid {
                                subs_r.remove(&msg_sid);
                            }
                        }
                    }
                    Ok(ServerOp::Ping) => {
                        if ev_tx.send(ReaderEvent::SendPong).is_err() {
                            break;
                        }
                    }
                    Ok(ServerOp::Pong) => {
                        if ev_tx.send(ReaderEvent::GotPong).is_err() {
                            break;
                        }
                    }
                    Ok(ServerOp::Info(info)) => {
                        *info_r.write().unwrap_or_else(|e| e.into_inner()) = Some(info);
                    }
                    Ok(ServerOp::Ok) => {}
                    Ok(ServerOp::Err(msg)) => {
                        let _ = ev_tx.send(ReaderEvent::ServerErr(msg));
                    }
                    Err(_) => break,
                }
            }
            let _ = dead_tx_r.send(true);
        });

        let mut pending_pings: VecDeque<oneshot::Sender<Result<(), EmqError>>> = VecDeque::new();
        let mut keepalive = tokio::time::interval(Duration::from_secs(KEEPALIVE_INTERVAL_SECS));
        keepalive.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
        keepalive.tick().await; // consume immediate first tick
        let mut write_buf = BytesMut::with_capacity(4096);
        let mut unacked_keepalive = 0usize;

        loop {
            tokio::select! {
                _ = stop_rx.changed() => {
                    if *stop_rx.borrow() {
                        break;
                    }
                }
                _ = conn_dead_rx.changed() => {
                    if *conn_dead_rx.borrow() {
                        break;
                    }
                }
                ev = ev_rx.recv() => {
                    match ev {
                        Some(ReaderEvent::SendPong) => {
                            write_buf.clear();
                            encode_pong(&mut write_buf);
                            if wr_half.write_all(&write_buf).await.is_err() || wr_half.flush().await.is_err() {
                                break;
                            }
                        }
                        Some(ReaderEvent::GotPong) => {
                            if let Some(tx) = pending_pings.pop_front() {
                                let _ = tx.send(Ok(()));
                            } else {
                                unacked_keepalive = unacked_keepalive.saturating_sub(1);
                            }
                        }
                        Some(ReaderEvent::ServerErr(msg)) => {
                            if let Some(tx) = pending_pings.pop_front() {
                                let _ = tx.send(Err(EmqError::server(msg)));
                            }
                        }
                        None => break,
                    }
                }
                cmd = cmd_rx.recv() => {
                    let Some(first) = cmd else {
                        break;
                    };
                    write_buf.clear();
                    let push_cmd = |c: SessionCmd, buf: &mut BytesMut, pings: &mut VecDeque<oneshot::Sender<Result<(), EmqError>>>| {
                        match c {
                            SessionCmd::Write(raw) => buf.extend_from_slice(&raw),
                            SessionCmd::Ping(tx) => {
                                encode_ping(buf);
                                pings.push_back(tx);
                            }
                        }
                    };
                    push_cmd(first, &mut write_buf, &mut pending_pings);
                    // Drain any queued outbound writes into a single coalesced write_all + flush
                    let mut coalesced = 0usize;
                    while coalesced < 128 {
                        match cmd_rx.try_recv() {
                            Ok(more) => {
                                push_cmd(more, &mut write_buf, &mut pending_pings);
                                coalesced += 1;
                            }
                            Err(_) => break,
                        }
                    }
                    if !write_buf.is_empty() {
                        if wr_half.write_all(&write_buf).await.is_err() || wr_half.flush().await.is_err() {
                            break;
                        }
                    }
                }
                _ = keepalive.tick() => {
                    if unacked_keepalive >= 2 {
                        break;
                    }
                    write_buf.clear();
                    encode_ping(&mut write_buf);
                    unacked_keepalive += 1;
                    if wr_half.write_all(&write_buf).await.is_err() || wr_half.flush().await.is_err() {
                        break;
                    }
                }
            }
        }

        // Tear down current connection cleanly
        ctx.connected.store(false, Ordering::Release);
        let _ = wr_half.shutdown().await;
        reader_handle.abort();
        let _ = reader_handle.await;

        for tx in pending_pings.drain(..) {
            let _ = tx.send(Err(EmqError::io("NATS 连接断开")));
        }
    }

    ctx.connected.store(false, Ordering::Release);
}
