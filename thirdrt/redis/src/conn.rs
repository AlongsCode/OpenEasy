//! 异步 TCP / TLS (`rediss://`) 连接、自动重连连接池、单 RTT 管道与集群 MOVED/ASK 重定向基础。

use std::collections::VecDeque;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

use bytes::BytesMut;
use rustls::pki_types::ServerName;
use tokio::io::{AsyncWriteExt, BufReader};
use tokio::net::TcpStream;
use tokio::sync::Semaphore;
use tokio::time::timeout;
use tokio_rustls::client::TlsStream;
use tokio_rustls::TlsConnector;

use crate::resp::{
    encode_command, encode_command_owned, read_resp_value, RedisError, RespValue,
};
use crate::runtime::build_tls_client_config;
use crate::url::RedisConfig;

const MAX_REDIRECTS: usize = 3;

pub enum RedisStream {
    Plain(BufReader<TcpStream>),
    Tls(BufReader<TlsStream<TcpStream>>),
}

impl RedisStream {
    pub async fn write_all_flush(&mut self, data: &[u8]) -> Result<(), RedisError> {
        match self {
            RedisStream::Plain(r) => {
                let s = r.get_mut();
                s.write_all(data)
                    .await
                    .map_err(|e| RedisError::io(format!("写入 Redis 连接失败: {e}")))
            }
            RedisStream::Tls(r) => {
                let s = r.get_mut();
                s.write_all(data)
                    .await
                    .map_err(|e| RedisError::io(format!("写入 Redis TLS 连接失败: {e}")))?;
                s.flush()
                    .await
                    .map_err(|e| RedisError::io(format!("刷新 Redis TLS 连接失败: {e}")))
            }
        }
    }

    pub async fn read_value(&mut self) -> Result<RespValue, RedisError> {
        match self {
            RedisStream::Plain(r) => read_resp_value(r).await,
            RedisStream::Tls(r) => read_resp_value(r).await,
        }
    }
}

pub struct RedisConn {
    pub stream: RedisStream,
    pub write_buf: BytesMut,
    pub db: i32,
    pub last_used: Instant,
}

impl RedisConn {
    pub async fn connect(cfg: &RedisConfig) -> Result<Self, RedisError> {
        Self::connect_target(cfg, &cfg.host, cfg.port, cfg.db).await
    }

    pub async fn connect_target(
        cfg: &RedisConfig,
        host: &str,
        port: u16,
        db: i32,
    ) -> Result<Self, RedisError> {
        let dur = cfg.timeout();
        let addr = if host.contains(':') && !host.starts_with('[') {
            format!("[{host}]:{port}")
        } else {
            format!("{host}:{port}")
        };
        let tcp = timeout(dur, TcpStream::connect(&addr))
            .await
            .map_err(|_| RedisError::timeout(format!("连接 Redis ({addr}) 超时")))?
            .map_err(|e| RedisError::io(format!("连接 Redis ({addr}) 失败: {e}")))?;
        let _ = tcp.set_nodelay(true);

        let stream = if cfg.tls {
            let sni = ServerName::try_from(host.to_string())
                .map_err(|_| RedisError::invalid(format!("无效的 Redis TLS 主机名: {host}")))?;
            let connector = TlsConnector::from(build_tls_client_config(cfg.tls_insecure));
            let tls = timeout(dur, connector.connect(sni, tcp))
                .await
                .map_err(|_| RedisError::timeout(format!("Redis TLS 握手 ({addr}) 超时")))?
                .map_err(|e| RedisError::io(format!("Redis TLS 握手 ({addr}) 失败: {e}")))?;
            RedisStream::Tls(BufReader::with_capacity(16 * 1024, tls))
        } else {
            RedisStream::Plain(BufReader::with_capacity(16 * 1024, tcp))
        };

        let mut conn = Self {
            stream,
            write_buf: BytesMut::with_capacity(4096),
            db: 0,
            last_used: Instant::now(),
        };

        if let Some(pass) = cfg.password.as_deref() {
            let resp = if let Some(user) = cfg.username.as_deref() {
                conn.cmd(&[b"AUTH", user.as_bytes(), pass.as_bytes()], dur)
                    .await?
            } else {
                conn.cmd(&[b"AUTH", pass.as_bytes()], dur).await?
            };
            resp.into_error_checked()?;
        }

        if db != 0 {
            let db_s = db.to_string();
            let resp = conn.cmd(&[b"SELECT", db_s.as_bytes()], dur).await?;
            resp.into_error_checked()?;
            conn.db = db;
        }

        conn.last_used = Instant::now();
        Ok(conn)
    }

    pub async fn cmd(
        &mut self,
        args: &[&[u8]],
        dur: Duration,
    ) -> Result<RespValue, RedisError> {
        let Self {
            stream,
            write_buf,
            last_used,
            ..
        } = self;
        write_buf.clear();
        encode_command(args, write_buf);
        timeout(dur, stream.write_all_flush(&write_buf[..]))
            .await
            .map_err(|_| RedisError::timeout("发送 Redis 命令超时"))??;
        let val = timeout(dur, stream.read_value())
            .await
            .map_err(|_| RedisError::timeout("等待 Redis 响应超时"))??;
        *last_used = Instant::now();
        Ok(val)
    }

    pub async fn pipeline(
        &mut self,
        commands: &[Vec<Vec<u8>>],
        dur: Duration,
    ) -> Result<Vec<RespValue>, RedisError> {
        if commands.is_empty() {
            return Ok(Vec::new());
        }
        let Self {
            stream,
            write_buf,
            last_used,
            ..
        } = self;
        write_buf.clear();
        for cmd in commands {
            encode_command_owned(cmd, write_buf);
        }
        timeout(dur, stream.write_all_flush(&write_buf[..]))
            .await
            .map_err(|_| RedisError::timeout("发送 Redis 管道批次超时"))??;

        let mut results = Vec::with_capacity(commands.len());
        for _ in 0..commands.len() {
            let val = timeout(dur, stream.read_value())
                .await
                .map_err(|_| RedisError::timeout("读取 Redis 管道响应超时"))??;
            results.push(val);
        }
        *last_used = Instant::now();
        Ok(results)
    }

    pub async fn send_only(&mut self, args: &[&[u8]], dur: Duration) -> Result<(), RedisError> {
        let Self {
            stream,
            write_buf,
            last_used,
            ..
        } = self;
        write_buf.clear();
        encode_command(args, write_buf);
        timeout(dur, stream.write_all_flush(&write_buf[..]))
            .await
            .map_err(|_| RedisError::timeout("发送 Redis 指令超时"))??;
        *last_used = Instant::now();
        Ok(())
    }

    pub async fn read_one(&mut self) -> Result<RespValue, RedisError> {
        let v = self.stream.read_value().await?;
        self.last_used = Instant::now();
        Ok(v)
    }
}

fn parse_cluster_redirect(err: &str) -> Option<(bool, String, u16)> {
    // Format: "MOVED <slot> <host:port>" or "ASK <slot> <host:port>"
    let mut parts = err.split_whitespace();
    let kind = parts.next()?;
    let is_ask = match kind {
        "MOVED" => false,
        "ASK" => true,
        _ => return None,
    };
    let _slot = parts.next()?;
    let hostport = parts.next()?;
    let (host, port_str) = if let Some(rest) = hostport.strip_prefix('[') {
        let end = rest.find(']')?;
        let h = &rest[..end];
        let p = rest[end + 1..].strip_prefix(':')?;
        (h, p)
    } else {
        hostport.rsplit_once(':')?
    };
    let port = port_str.parse::<u16>().ok()?;
    Some((is_ask, host.to_string(), port))
}

/// 线程安全异步连接池：支持并发信号量限流、断线自动重连、单 RTT 管道与集群重定向。
pub struct RedisPool {
    cfg: RwLock<Arc<RedisConfig>>,
    sem: Arc<Semaphore>,
    idle: Mutex<VecDeque<RedisConn>>,
    closed: AtomicBool,
}

impl RedisPool {
    pub async fn connect(cfg: RedisConfig) -> Result<Self, RedisError> {
        let first = RedisConn::connect(&cfg).await?;
        let pool_size = cfg.pool_size.clamp(1, 256);
        let mut q = VecDeque::with_capacity(pool_size);
        q.push_back(first);
        Ok(Self {
            cfg: RwLock::new(Arc::new(cfg)),
            sem: Arc::new(Semaphore::new(pool_size)),
            idle: Mutex::new(q),
            closed: AtomicBool::new(false),
        })
    }

    pub fn config_snapshot(&self) -> Arc<RedisConfig> {
        Arc::clone(&self.cfg.read().unwrap_or_else(|e| e.into_inner()))
    }

    pub fn is_closed(&self) -> bool {
        self.closed.load(Ordering::Acquire)
    }

    pub fn close(&self) {
        self.closed.store(true, Ordering::Release);
        let mut q = self.idle.lock().unwrap_or_else(|e| e.into_inner());
        q.clear();
    }

    fn pop_idle(&self, target_db: i32) -> Option<RedisConn> {
        let mut q = self.idle.lock().unwrap_or_else(|e| e.into_inner());
        while let Some(c) = q.pop_front() {
            if c.db == target_db {
                return Some(c);
            }
            // Discard connection on stale DB
        }
        None
    }

    fn push_idle(&self, conn: RedisConn) {
        if self.is_closed() {
            return;
        }
        let cfg = self.config_snapshot();
        if conn.db != cfg.db {
            return;
        }
        let mut q = self.idle.lock().unwrap_or_else(|e| e.into_inner());
        if q.len() < cfg.pool_size {
            q.push_back(conn);
        }
    }

    pub async fn select_db(&self, db: i32) -> Result<(), RedisError> {
        if self.is_closed() {
            return Err(RedisError::io("Redis 连接池已关闭"));
        }
        if db < 0 {
            return Err(RedisError::invalid(format!("无效的库号: {db}")));
        }
        let mut new_cfg = (*self.config_snapshot()).clone();
        new_cfg.db = db;
        let conn = RedisConn::connect(&new_cfg).await?;
        {
            let mut w = self.cfg.write().unwrap_or_else(|e| e.into_inner());
            *w = Arc::new(new_cfg);
        }
        {
            let mut q = self.idle.lock().unwrap_or_else(|e| e.into_inner());
            q.clear();
            q.push_back(conn);
        }
        Ok(())
    }

    pub async fn execute(&self, args: &[&[u8]]) -> Result<RespValue, RedisError> {
        if self.is_closed() {
            return Err(RedisError::io("Redis 连接已关闭"));
        }
        let cfg = self.config_snapshot();
        let dur = cfg.timeout();
        let _permit = timeout(dur, self.sem.acquire())
            .await
            .map_err(|_| RedisError::timeout("等待 Redis 连接池空闲连接超时"))?
            .map_err(|_| RedisError::io("Redis 连接池信号量已关闭"))?;

        let (mut conn, reused) = match self.pop_idle(cfg.db) {
            Some(c) => (c, true),
            None => (RedisConn::connect(&cfg).await?, false),
        };

        let first_res = conn.cmd(args, dur).await;
        let resp = match first_res {
            Ok(v) => {
                self.push_idle(conn);
                v
            }
            Err(e) if reused && e.is_io => {
                // Transparent single reconnect for stale pooled connections
                let mut fresh = RedisConn::connect(&cfg).await?;
                let v = fresh.cmd(args, dur).await?;
                self.push_idle(fresh);
                v
            }
            Err(e) => return Err(e),
        };

        // Handle basic Redis Cluster MOVED / ASK redirects (up to MAX_REDIRECTS hops)
        if let RespValue::Error(ref err_msg) = resp {
            if let Some((mut is_ask, mut host, mut port)) = parse_cluster_redirect(err_msg) {
                for _ in 0..MAX_REDIRECTS {
                    let mut rconn = RedisConn::connect_target(&cfg, &host, port, 0).await?;
                    if is_ask {
                        let ask_res = rconn.cmd(&[b"ASKING"], dur).await?;
                        ask_res.into_error_checked()?;
                    }
                    let rv = rconn.cmd(args, dur).await?;
                    if let RespValue::Error(ref next_err) = rv {
                        if let Some((na, nh, np)) = parse_cluster_redirect(next_err) {
                            is_ask = na;
                            host = nh;
                            port = np;
                            continue;
                        }
                    }
                    return rv.into_error_checked();
                }
            }
        }

        resp.into_error_checked()
    }

    pub async fn execute_pipeline(
        &self,
        commands: &[Vec<Vec<u8>>],
    ) -> Result<Vec<RespValue>, RedisError> {
        if self.is_closed() {
            return Err(RedisError::io("Redis 连接已关闭"));
        }
        if commands.is_empty() {
            return Ok(Vec::new());
        }
        let cfg = self.config_snapshot();
        let dur = cfg.timeout();
        let _permit = timeout(dur, self.sem.acquire())
            .await
            .map_err(|_| RedisError::timeout("等待 Redis 连接池空闲连接超时"))?
            .map_err(|_| RedisError::io("Redis 连接池信号量已关闭"))?;

        let (mut conn, reused) = match self.pop_idle(cfg.db) {
            Some(c) => (c, true),
            None => (RedisConn::connect(&cfg).await?, false),
        };

        match conn.pipeline(commands, dur).await {
            Ok(vals) => {
                self.push_idle(conn);
                Ok(vals)
            }
            Err(e) if reused && e.is_io => {
                let mut fresh = RedisConn::connect(&cfg).await?;
                let vals = fresh.pipeline(commands, dur).await?;
                self.push_idle(fresh);
                Ok(vals)
            }
            Err(e) => Err(e),
        }
    }
}
