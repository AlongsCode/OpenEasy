//! `消息队列客户端` 核心状态管理与同步/异步操作编排。
//!
//! 设计特点：
//! - 每次活跃连接使用独立 Reader/Writer 协程对，避免 `select!` 中途取消导致半帧破坏；
//! - 支持标准 NATS STARTTLS（`INFO` -> TLS 升级 -> `CONNECT`）以及 `?tls_first=1` 直连 TLS；
//! - 共享通配符收件箱 `_INBOX.<uuid>.*`，无需每次请求单独发送 `SUB`/`UNSUB` 即可完成请求-回复与 JetStream API 交互；
//! - 断线后按指数退避自动重连，并自动恢复收件箱及全部活跃订阅。

mod session;

pub use self::session::NatsSession;

use core::pin::Pin;
use core::task::{Context, Poll};
use tokio::io::{AsyncRead, AsyncWrite, ReadBuf};
use tokio::net::TcpStream;
use tokio_rustls::client::TlsStream;

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::Duration;

use dashmap::DashMap;
use tokio::sync::mpsc;
use tokio::time::timeout;

use crate::consumer::AutoConsumerHandle;
use crate::jetstream::{self, QueueMessageInner};
use crate::protocol::{parse_nats_url, EmqError, NatsHeaders, NatsMessage};
use crate::types::{
    block_on, complete_async_bool, complete_async_compound, complete_async_json_str,
    complete_async_text, fail_async_task, tokio_handle, TYPE_QUEUE_MSG,
};

// ============================================================================
// 1. Unified Plain / TLS Async Stream
// ============================================================================

pub enum NatsIoStream {
    Plain(TcpStream),
    Tls(Box<TlsStream<TcpStream>>),
}

impl AsyncRead for NatsIoStream {
    fn poll_read(
        self: Pin<&mut Self>,
        cx: &mut Context<'_>,
        buf: &mut ReadBuf<'_>,
    ) -> Poll<std::io::Result<()>> {
        match self.get_mut() {
            NatsIoStream::Plain(s) => Pin::new(s).poll_read(cx, buf),
            NatsIoStream::Tls(s) => Pin::new(s.as_mut()).poll_read(cx, buf),
        }
    }
}

impl AsyncWrite for NatsIoStream {
    fn poll_write(
        self: Pin<&mut Self>,
        cx: &mut Context<'_>,
        buf: &[u8],
    ) -> Poll<std::io::Result<usize>> {
        match self.get_mut() {
            NatsIoStream::Plain(s) => Pin::new(s).poll_write(cx, buf),
            NatsIoStream::Tls(s) => Pin::new(s.as_mut()).poll_write(cx, buf),
        }
    }

    fn poll_flush(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<std::io::Result<()>> {
        match self.get_mut() {
            NatsIoStream::Plain(s) => Pin::new(s).poll_flush(cx),
            NatsIoStream::Tls(s) => Pin::new(s.as_mut()).poll_flush(cx),
        }
    }

    fn poll_shutdown(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<std::io::Result<()>> {
        match self.get_mut() {
            NatsIoStream::Plain(s) => Pin::new(s).poll_shutdown(cx),
            NatsIoStream::Tls(s) => Pin::new(s.as_mut()).poll_shutdown(cx),
        }
    }
}


pub struct MqClientInner {
    session: RwLock<Option<Arc<NatsSession>>>,
    last_error: Mutex<String>,
    has_error: AtomicBool,
    imperative_subs: DashMap<u64, Arc<tokio::sync::Mutex<mpsc::UnboundedReceiver<NatsMessage>>>>,
    auto_consumer: Mutex<Option<Arc<AutoConsumerHandle>>>,
}

impl Default for MqClientInner {
    fn default() -> Self {
        Self::new()
    }
}

impl MqClientInner {
    pub fn new() -> Self {
        Self {
            session: RwLock::new(None),
            last_error: Mutex::new(String::new()),
            has_error: AtomicBool::new(false),
            imperative_subs: DashMap::new(),
            auto_consumer: Mutex::new(None),
        }
    }

    pub fn set_last_error(&self, msg: impl Into<String>) {
        let msg = msg.into();
        if let Ok(mut g) = self.last_error.lock() {
            let non_empty = !msg.is_empty();
            *g = msg;
            self.has_error.store(non_empty, Ordering::Release);
        }
    }

    #[inline]
    pub fn clear_last_error(&self) {
        if !self.has_error.load(Ordering::Acquire) {
            return;
        }
        if let Ok(mut g) = self.last_error.lock() {
            g.clear();
            self.has_error.store(false, Ordering::Release);
        }
    }

    pub fn last_error(&self) -> String {
        if !self.has_error.load(Ordering::Acquire) {
            return String::new();
        }
        self.last_error
            .lock()
            .map(|g| g.clone())
            .unwrap_or_default()
    }

    pub fn session_arc(&self) -> Result<Arc<NatsSession>, EmqError> {
        let guard = self.session.read().unwrap_or_else(|e| e.into_inner());
        match guard.as_ref() {
            Some(s) if !s.is_closed() => Ok(Arc::clone(s)),
            _ => Err(EmqError::not_connected()),
        }
    }

    pub fn is_connected(&self) -> bool {
        self.session
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .as_ref()
            .map(|s| s.is_connected())
            .unwrap_or(false)
    }

    pub fn close(&self) {
        self.stop_auto_consume();
        self.imperative_subs.clear();
        let old = self
            .session
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .take();
        if let Some(s) = old {
            s.close();
        }
    }

    pub async fn connect_inner(
        &self,
        url: &str,
        timeout_ms: Option<u64>,
    ) -> Result<(), EmqError> {
        let cfg = parse_nats_url(url, timeout_ms)?;
        let new_sess = NatsSession::connect(cfg).await?;
        self.stop_auto_consume();
        self.imperative_subs.clear();
        let old = {
            let mut w = self.session.write().unwrap_or_else(|e| e.into_inner());
            w.replace(new_sess)
        };
        if let Some(s) = old {
            s.close();
        }
        self.clear_last_error();
        Ok(())
    }

    pub fn connect_sync(&self, url: &str, timeout_ms: Option<u64>) -> bool {
        match block_on(self.connect_inner(url, timeout_ms)) {
            Ok(()) => true,
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn connect_async(self: Arc<Self>, url: String, timeout_ms: Option<u64>) -> i64 {
        let Some(task) = edk::host::AsyncTask::new("消息队列客户端.异步连接") else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            match self.connect_inner(&url, timeout_ms).await {
                Ok(()) => complete_async_bool(task, true),
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    pub fn ping_sync(&self) -> bool {
        let res = block_on(async {
            let s = self.session_arc()?;
            s.ping(None).await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub async fn publish_bytes_inner(
        &self,
        subject: &str,
        payload: &[u8],
        reply_to: Option<&str>,
        headers_json: Option<&str>,
    ) -> Result<(), EmqError> {
        let s = self.session_arc()?;
        let reply = reply_to.map(str::trim).filter(|r| !r.is_empty());
        let hdrs = match headers_json.map(str::trim).filter(|h| !h.is_empty()) {
            Some(js) => Some(NatsHeaders::from_json_str(js)?),
            None => None,
        };
        s.publish(subject, reply, hdrs.as_ref(), payload).await
    }

    pub fn publish_bytes_sync(
        &self,
        subject: &str,
        payload: &[u8],
        reply_to: Option<&str>,
        headers_json: Option<&str>,
    ) -> bool {
        match block_on(self.publish_bytes_inner(subject, payload, reply_to, headers_json)) {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn publish_bytes_async(
        self: Arc<Self>,
        source: &'static str,
        subject: String,
        payload: Vec<u8>,
        reply_to: Option<String>,
        headers_json: Option<String>,
    ) -> i64 {
        let Some(task) = edk::host::AsyncTask::new(source) else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            match self
                .publish_bytes_inner(
                    &subject,
                    &payload,
                    reply_to.as_deref(),
                    headers_json.as_deref(),
                )
                .await
            {
                Ok(()) => {
                    self.clear_last_error();
                    complete_async_bool(task, true);
                }
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    pub async fn request_msg_inner(
        &self,
        subject: &str,
        payload: &[u8],
        timeout_ms: Option<u64>,
    ) -> Result<Arc<QueueMessageInner>, EmqError> {
        let s = self.session_arc()?;
        let dur = timeout_ms.filter(|&ms| ms > 0).map(Duration::from_millis);
        let raw = s.request(subject, None, payload, dur).await?;
        Ok(Arc::new(QueueMessageInner::from_nats(raw, Some(s))))
    }

    pub fn request_text_sync(
        &self,
        subject: &str,
        payload: &str,
        timeout_ms: Option<u64>,
    ) -> String {
        match block_on(self.request_msg_inner(subject, payload.as_bytes(), timeout_ms)) {
            Ok(msg) => {
                self.clear_last_error();
                msg.text()
            }
            Err(e) => {
                self.set_last_error(e.message);
                String::new()
            }
        }
    }

    pub fn request_text_async(
        self: Arc<Self>,
        subject: String,
        payload: String,
        timeout_ms: Option<u64>,
    ) -> i64 {
        let Some(task) = edk::host::AsyncTask::new("消息队列客户端.异步请求") else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            match self
                .request_msg_inner(&subject, payload.as_bytes(), timeout_ms)
                .await
            {
                Ok(msg) => {
                    self.clear_last_error();
                    complete_async_text(task, msg.text());
                }
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    pub fn request_msg_sync(
        &self,
        subject: &str,
        payload: &str,
        timeout_ms: Option<u64>,
    ) -> Arc<QueueMessageInner> {
        match block_on(self.request_msg_inner(subject, payload.as_bytes(), timeout_ms)) {
            Ok(msg) => {
                self.clear_last_error();
                msg
            }
            Err(e) => {
                self.set_last_error(e.message);
                Arc::new(QueueMessageInner::empty())
            }
        }
    }

    pub fn subscribe_sync(&self, subject: &str, queue_group: Option<&str>) -> i64 {
        let q = queue_group.map(str::trim).filter(|g| !g.is_empty());
        let res = block_on(async {
            let s = self.session_arc()?;
            s.subscribe(subject, q).await
        });
        match res {
            Ok((sid, rx)) => {
                self.imperative_subs
                    .insert(sid, Arc::new(tokio::sync::Mutex::new(rx)));
                self.clear_last_error();
                sid as i64
            }
            Err(e) => {
                self.set_last_error(e.message);
                0
            }
        }
    }

    pub async fn next_sub_msg_inner(
        &self,
        sid: i64,
        timeout_ms: Option<u64>,
    ) -> Result<Arc<QueueMessageInner>, EmqError> {
        if sid <= 0 {
            return Err(EmqError::invalid("无效的订阅ID"));
        }
        let s = self.session_arc()?;
        let rx_arc = self
            .imperative_subs
            .get(&(sid as u64))
            .map(|r| Arc::clone(r.value()))
            .ok_or_else(|| EmqError::invalid(format!("未找到订阅ID: {sid}")))?;
        let dur = Duration::from_millis(timeout_ms.unwrap_or(5_000).clamp(10, 300_000));
        let mut rx = rx_arc.lock().await;
        match timeout(dur, rx.recv()).await {
            Ok(Some(msg)) => Ok(Arc::new(QueueMessageInner::from_nats(msg, Some(s)))),
            Ok(None) => Err(EmqError::io("订阅通道已关闭")),
            Err(_) => Ok(Arc::new(QueueMessageInner::empty())),
        }
    }

    pub fn next_sub_msg_sync(&self, sid: i64, timeout_ms: Option<u64>) -> Arc<QueueMessageInner> {
        match block_on(self.next_sub_msg_inner(sid, timeout_ms)) {
            Ok(msg) => {
                self.clear_last_error();
                msg
            }
            Err(e) => {
                self.set_last_error(e.message);
                Arc::new(QueueMessageInner::empty())
            }
        }
    }

    pub fn next_sub_msg_async(self: Arc<Self>, sid: i64, timeout_ms: Option<u64>) -> i64 {
        let Some(task) = edk::host::AsyncTask::new("消息队列客户端.异步接收订阅消息") else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            match self.next_sub_msg_inner(sid, timeout_ms).await {
                Ok(msg) => {
                    self.clear_last_error();
                    complete_async_compound(task, TYPE_QUEUE_MSG, msg);
                }
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    pub fn unsubscribe_sync(&self, sid: i64, max_msgs: Option<u64>) -> bool {
        if sid <= 0 {
            self.set_last_error("无效的订阅ID");
            return false;
        }
        let sid_u = sid as u64;
        if max_msgs.unwrap_or(0) == 0 {
            self.imperative_subs.remove(&sid_u);
        }
        let res = block_on(async {
            let s = self.session_arc()?;
            s.unsubscribe(sid_u, max_msgs).await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    // ---- JetStream Delegates ----

    pub fn create_stream_sync(
        &self,
        stream_name: &str,
        subjects_json: &str,
        max_msgs: Option<i64>,
        max_age_secs: Option<i64>,
    ) -> bool {
        let res = block_on(async {
            let s = self.session_arc()?;
            jetstream::create_stream(&s, stream_name, subjects_json, max_msgs, max_age_secs).await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn delete_stream_sync(&self, stream_name: &str) -> bool {
        let res = block_on(async {
            let s = self.session_arc()?;
            jetstream::delete_stream(&s, stream_name).await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn jet_publish_sync(
        &self,
        subject: &str,
        payload: &str,
        msg_id: Option<&str>,
    ) -> String {
        let res = block_on(async {
            let s = self.session_arc()?;
            jetstream::jet_publish(&s, subject, payload.as_bytes(), msg_id).await
        });
        match res {
            Ok(ack_json) => {
                self.clear_last_error();
                ack_json
            }
            Err(e) => {
                self.set_last_error(e.message);
                String::new()
            }
        }
    }

    pub fn jet_publish_async(
        self: Arc<Self>,
        subject: String,
        payload: String,
        msg_id: Option<String>,
    ) -> i64 {
        let Some(task) = edk::host::AsyncTask::new("消息队列客户端.异步持久发布") else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            let res = async {
                let s = self.session_arc()?;
                jetstream::jet_publish(&s, &subject, payload.as_bytes(), msg_id.as_deref()).await
            }
            .await;
            match res {
                Ok(ack_json) => {
                    self.clear_last_error();
                    complete_async_json_str(task, &ack_json);
                }
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    pub fn create_consumer_sync(
        &self,
        stream_name: &str,
        consumer_name: &str,
        filter_subject: Option<&str>,
        max_deliver: Option<i32>,
    ) -> bool {
        let res = block_on(async {
            let s = self.session_arc()?;
            jetstream::create_consumer(
                &s,
                stream_name,
                consumer_name,
                filter_subject,
                max_deliver,
            )
            .await
        });
        match res {
            Ok(()) => {
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn pull_message_sync(
        &self,
        stream_name: &str,
        consumer_name: &str,
        timeout_ms: Option<u64>,
    ) -> Arc<QueueMessageInner> {
        let res = block_on(async {
            let s = self.session_arc()?;
            jetstream::pull_message(&s, stream_name, consumer_name, timeout_ms).await
        });
        match res {
            Ok(Some(msg)) => {
                self.clear_last_error();
                msg
            }
            Ok(None) => {
                self.clear_last_error();
                Arc::new(QueueMessageInner::empty())
            }
            Err(e) => {
                self.set_last_error(e.message);
                Arc::new(QueueMessageInner::empty())
            }
        }
    }

    pub fn pull_message_async(
        self: Arc<Self>,
        stream_name: String,
        consumer_name: String,
        timeout_ms: Option<u64>,
    ) -> i64 {
        let Some(task) = edk::host::AsyncTask::new("消息队列客户端.异步拉取消息") else {
            self.set_last_error("异步任务运行时不可用");
            return 0;
        };
        let tid = task.id();
        tokio_handle().spawn(async move {
            let res = async {
                let s = self.session_arc()?;
                jetstream::pull_message(&s, &stream_name, &consumer_name, timeout_ms).await
            }
            .await;
            match res {
                Ok(Some(msg)) => {
                    self.clear_last_error();
                    complete_async_compound(task, TYPE_QUEUE_MSG, msg);
                }
                Ok(None) => {
                    self.clear_last_error();
                    complete_async_compound(
                        task,
                        TYPE_QUEUE_MSG,
                        Arc::new(QueueMessageInner::empty()),
                    );
                }
                Err(e) => {
                    self.set_last_error(&e.message);
                    fail_async_task(task, &e);
                }
            }
        });
        tid
    }

    // ---- Auto-Consumer Delegates ----

    pub fn start_auto_consume_sync(&self) -> bool {
        let res = block_on(async {
            let s = self.session_arc()?;
            crate::consumer::start_auto_consumers(s).await
        });
        match res {
            Ok(handle) => {
                let prev = self
                    .auto_consumer
                    .lock()
                    .unwrap_or_else(|e| e.into_inner())
                    .replace(handle);
                if let Some(old) = prev {
                    old.stop();
                }
                self.clear_last_error();
                true
            }
            Err(e) => {
                self.set_last_error(e.message);
                false
            }
        }
    }

    pub fn stop_auto_consume(&self) {
        if let Ok(mut g) = self.auto_consumer.lock() {
            if let Some(h) = g.take() {
                h.stop();
            }
        }
    }

    pub fn auto_consume_count(&self) -> i32 {
        self.auto_consumer
            .lock()
            .ok()
            .and_then(|g| g.as_ref().map(|h| h.count() as i32))
            .unwrap_or(0)
    }
}

impl Drop for MqClientInner {
    fn drop(&mut self) {
        self.close();
    }
}
