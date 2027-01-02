//! 轻量级自包含异步 Redis RESP2 客户端（支持 `redis://` 与 `rediss://` TLS、连接复用/断线重连、
//! `GET`/`SETEX`/`DEL`/`INCR`/`PEXPIRE`/`PTTL`/`EVAL`），用于分布式 Session 与分布式令牌桶限流。
//! 不依赖 `thirdrt/redis`，仅复用本支持库已有的 `tokio` / `tokio-rustls` / `rustls` / `webpki-roots`。

use core::fmt;
use core::future::Future;
use core::pin::Pin;
use core::task::{Context, Poll};
use std::io;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Mutex;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use tokio::io::{AsyncBufRead, AsyncBufReadExt, AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt, BufStream, ReadBuf};
use tokio::net::TcpStream;
use tokio_rustls::client::TlsStream;
use tokio_rustls::TlsConnector;

const MAX_IDLE_CONNS: usize = 8;
const DEFAULT_IO_TIMEOUT_MS: u64 = 3000;
const RECONNECT_COOLDOWN_MS: u64 = 1500;
const MAX_RESP_DEPTH: usize = 16;

/// 原子分布式令牌桶 Lua 脚本（`KEYS[1]`, `ARGV = [rate, burst, now_ms, ttl_ms]`）。
/// 返回 `{allowed (0|1), retry_after_ms}`。
const TOKEN_BUCKET_LUA: &str = r#"
local key = KEYS[1]
local rate = tonumber(ARGV[1])
local burst = tonumber(ARGV[2])
local now_ms = tonumber(ARGV[3])
local ttl_ms = tonumber(ARGV[4])
local data = redis.call('HMGET', key, 'tokens', 'ts')
local tokens = tonumber(data[1])
local ts = tonumber(data[2])
if tokens == nil or ts == nil then
  tokens = burst
  ts = now_ms
else
  local delta = math.max(0, now_ms - ts) / 1000.0
  tokens = math.min(burst, tokens + delta * rate)
  ts = now_ms
end
local allowed = 0
local retry_ms = 0
if tokens >= 1.0 then
  tokens = tokens - 1.0
  allowed = 1
else
  retry_ms = math.ceil((1.0 - tokens) / rate * 1000.0)
end
redis.call('HSET', key, 'tokens', tostring(tokens), 'ts', tostring(ts))
redis.call('PEXPIRE', key, ttl_ms)
return {allowed, retry_ms}
"#;

#[derive(Debug, Clone)]
pub enum RedisError {
    InvalidUrl(String),
    Io(String),
    Protocol(String),
    /// Redis 服务端明确返回的 RESP2 `-ERR ...` 错误（底层连接仍健康可复用）。
    Server(String),
}

impl fmt::Display for RedisError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidUrl(s) => write!(f, "invalid redis url: {s}"),
            Self::Io(s) => write!(f, "redis io error: {s}"),
            Self::Protocol(s) => write!(f, "redis protocol error: {s}"),
            Self::Server(s) => write!(f, "redis server error: {s}"),
        }
    }
}

impl std::error::Error for RedisError {}

#[derive(Debug, Clone, PartialEq)]
pub enum RespValue {
    SimpleString(String),
    Error(String),
    Integer(i64),
    BulkString(Vec<u8>),
    Null,
    Array(Vec<RespValue>),
}

#[derive(Debug, Clone)]
pub struct RedisConfig {
    pub host: String,
    pub port: u16,
    pub tls: bool,
    pub insecure_tls: bool,
    pub username: Option<String>,
    pub password: Option<String>,
    pub db: u32,
    pub io_timeout: Duration,
}

impl RedisConfig {
    /// 解析 `redis://[:pass@]host[:port][/db][?timeout=ms&insecure=1]` 或 `rediss://...` 连接串。
    pub fn parse(raw: &str) -> Result<Self, RedisError> {
        let trimmed = raw.trim();
        let (tls, rest) = if let Some(r) = trimmed.strip_prefix("rediss://") {
            (true, r)
        } else if let Some(r) = trimmed.strip_prefix("redis://") {
            (false, r)
        } else if trimmed.len() >= 9 && trimmed[..9].eq_ignore_ascii_case("rediss://") {
            (true, &trimmed[9..])
        } else if trimmed.len() >= 8 && trimmed[..8].eq_ignore_ascii_case("redis://") {
            (false, &trimmed[8..])
        } else {
            return Err(RedisError::InvalidUrl(
                "scheme must be redis:// or rediss://".to_string(),
            ));
        };

        // 拆分查询参数
        let (before_query, query_str) = match rest.split_once('?') {
            Some((a, b)) => (a, Some(b)),
            None => (rest, None),
        };

        let mut insecure_tls = false;
        let mut timeout_ms = DEFAULT_IO_TIMEOUT_MS;
        if let Some(q) = query_str {
            let params = crate::runtime::parse_query_string(q);
            if let Some(v) = params.get("insecure") {
                insecure_tls = matches!(v.to_ascii_lowercase().as_str(), "1" | "true" | "yes");
            }
            if let Some(v) = params.get("timeout") {
                if let Ok(ms) = v.parse::<u64>() {
                    timeout_ms = ms.clamp(200, 30_000);
                }
            }
        }

        // 拆分路径 `/db`
        let (authority, db_part) = match before_query.split_once('/') {
            Some((a, b)) => (a, Some(b)),
            None => (before_query, None),
        };

        let db = if let Some(p) = db_part {
            let seg = p.trim().trim_matches('/');
            if seg.is_empty() {
                0
            } else {
                seg.parse::<u32>()
                    .map_err(|_| RedisError::InvalidUrl(format!("invalid db index '{seg}'")))?
            }
        } else {
            0
        };

        // 拆分认证 `user:pass@host:port`（取最后一个 `@`，容忍密码中未转义的 `@`）
        let (userinfo, hostport) = match authority.rsplit_once('@') {
            Some((u, h)) => (Some(u), h),
            None => (None, authority),
        };

        let (username, password) = if let Some(ui) = userinfo {
            if let Some((u, p)) = ui.split_once(':') {
                let u_dec = crate::runtime::percent_decode(u);
                let p_dec = crate::runtime::percent_decode(p);
                let uname = if u_dec.is_empty() { None } else { Some(u_dec) };
                let pwd = if p_dec.is_empty() { None } else { Some(p_dec) };
                (uname, pwd)
            } else {
                let p_dec = crate::runtime::percent_decode(ui);
                (None, if p_dec.is_empty() { None } else { Some(p_dec) })
            }
        } else {
            (None, None)
        };

        // 解析主机与端口（支持 IPv6 `[::1]:6379`）
        let (host, port) = if let Some(after_lb) = hostport.strip_prefix('[') {
            let (h, rem) = after_lb
                .split_once(']')
                .ok_or_else(|| RedisError::InvalidUrl("unclosed IPv6 bracket".to_string()))?;
            let port = if rem.is_empty() {
                6379
            } else if let Some(p_str) = rem.strip_prefix(':') {
                parse_port(p_str)?
            } else {
                return Err(RedisError::InvalidUrl(format!(
                    "unexpected trailing host text '{rem}'"
                )));
            };
            (h.trim().to_string(), port)
        } else if let Some((h, p_str)) = hostport.rsplit_once(':') {
            (h.trim().to_string(), parse_port(p_str)?)
        } else {
            (hostport.trim().to_string(), 6379)
        };

        if host.is_empty() {
            return Err(RedisError::InvalidUrl("empty host".to_string()));
        }

        Ok(Self {
            host,
            port,
            tls,
            insecure_tls,
            username,
            password,
            db,
            io_timeout: Duration::from_millis(timeout_ms),
        })
    }
}

fn parse_port(p_str: &str) -> Result<u16, RedisError> {
    let p: u16 = p_str
        .trim()
        .parse()
        .map_err(|_| RedisError::InvalidUrl(format!("invalid port '{p_str}'")))?;
    if p == 0 {
        return Err(RedisError::InvalidUrl("port cannot be 0".to_string()));
    }
    Ok(p)
}

enum RedisStream {
    Plain(TcpStream),
    Tls(Box<TlsStream<TcpStream>>),
}

impl AsyncRead for RedisStream {
    fn poll_read(
        self: Pin<&mut Self>,
        cx: &mut Context<'_>,
        buf: &mut ReadBuf<'_>,
    ) -> Poll<io::Result<()>> {
        match self.get_mut() {
            RedisStream::Plain(s) => Pin::new(s).poll_read(cx, buf),
            RedisStream::Tls(s) => Pin::new(s.as_mut()).poll_read(cx, buf),
        }
    }
}

impl AsyncWrite for RedisStream {
    fn poll_write(
        self: Pin<&mut Self>,
        cx: &mut Context<'_>,
        buf: &[u8],
    ) -> Poll<io::Result<usize>> {
        match self.get_mut() {
            RedisStream::Plain(s) => Pin::new(s).poll_write(cx, buf),
            RedisStream::Tls(s) => Pin::new(s.as_mut()).poll_write(cx, buf),
        }
    }

    fn poll_flush(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<io::Result<()>> {
        match self.get_mut() {
            RedisStream::Plain(s) => Pin::new(s).poll_flush(cx),
            RedisStream::Tls(s) => Pin::new(s.as_mut()).poll_flush(cx),
        }
    }

    fn poll_shutdown(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<io::Result<()>> {
        match self.get_mut() {
            RedisStream::Plain(s) => Pin::new(s).poll_shutdown(cx),
            RedisStream::Tls(s) => Pin::new(s.as_mut()).poll_shutdown(cx),
        }
    }
}

pub fn encode_resp_command(args: &[&[u8]]) -> Vec<u8> {
    let mut out = Vec::with_capacity(32 + args.iter().map(|a| a.len() + 12).sum::<usize>());
    out.extend_from_slice(format!("*{}\r\n", args.len()).as_bytes());
    for arg in args {
        out.extend_from_slice(format!("${}\r\n", arg.len()).as_bytes());
        out.extend_from_slice(arg);
        out.extend_from_slice(b"\r\n");
    }
    out
}

async fn read_crlf_line<R: AsyncBufRead + Unpin>(reader: &mut R) -> Result<Vec<u8>, RedisError> {
    let mut buf = Vec::with_capacity(64);
    let n = reader
        .read_until(b'\n', &mut buf)
        .await
        .map_err(|e| RedisError::Io(e.to_string()))?;
    if n == 0 {
        return Err(RedisError::Io("unexpected EOF from redis".to_string()));
    }
    if buf.ends_with(b"\n") {
        buf.pop();
    }
    if buf.ends_with(b"\r") {
        buf.pop();
    }
    Ok(buf)
}

fn read_resp_value<'a, R: AsyncBufRead + Unpin + Send + 'a>(
    reader: &'a mut R,
    depth: usize,
) -> Pin<Box<dyn Future<Output = Result<RespValue, RedisError>> + Send + 'a>> {
    Box::pin(async move {
        if depth > MAX_RESP_DEPTH {
            return Err(RedisError::Protocol("RESP nesting depth exceeded".to_string()));
        }
        let line = read_crlf_line(reader).await?;
        let Some((&prefix, payload)) = line.split_first() else {
            return Err(RedisError::Protocol("empty RESP line".to_string()));
        };
        let payload_str = || String::from_utf8_lossy(payload).into_owned();
        match prefix {
            b'+' => Ok(RespValue::SimpleString(payload_str())),
            b'-' => Ok(RespValue::Error(payload_str())),
            b':' => {
                let s = payload_str();
                let n = s
                    .trim()
                    .parse::<i64>()
                    .map_err(|_| RedisError::Protocol(format!("invalid RESP integer '{s}'")))?;
                Ok(RespValue::Integer(n))
            }
            b'$' => {
                let s = payload_str();
                let len = s
                    .trim()
                    .parse::<isize>()
                    .map_err(|_| RedisError::Protocol(format!("invalid bulk length '{s}'")))?;
                if len < 0 {
                    return Ok(RespValue::Null);
                }
                let mut data = vec![0u8; len as usize];
                if len > 0 {
                    reader
                        .read_exact(&mut data)
                        .await
                        .map_err(|e| RedisError::Io(e.to_string()))?;
                }
                let mut crlf = [0u8; 2];
                reader
                    .read_exact(&mut crlf)
                    .await
                    .map_err(|e| RedisError::Io(e.to_string()))?;
                Ok(RespValue::BulkString(data))
            }
            b'*' => {
                let s = payload_str();
                let count = s
                    .trim()
                    .parse::<isize>()
                    .map_err(|_| RedisError::Protocol(format!("invalid array length '{s}'")))?;
                if count < 0 {
                    return Ok(RespValue::Null);
                }
                let mut items = Vec::with_capacity((count as usize).min(1024));
                for _ in 0..count {
                    items.push(read_resp_value(reader, depth + 1).await?);
                }
                Ok(RespValue::Array(items))
            }
            other => Err(RedisError::Protocol(format!(
                "unexpected RESP prefix byte 0x{other:02x}"
            ))),
        }
    })
}

/// 线程安全、支持连接池复用、自动重连与断线快速降级冷却的异步 RESP2 Redis 客户端。
pub struct RedisClient {
    cfg: RedisConfig,
    pool: Mutex<Vec<BufStream<RedisStream>>>,
    /// 断线后短暂熔断截止时间戳（Unix 毫秒），避免 Redis 宕机时每个请求重复等待连接超时。
    down_until_ms: AtomicU64,
}

fn now_epoch_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

impl fmt::Debug for RedisClient {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("RedisClient")
            .field("host", &self.cfg.host)
            .field("port", &self.cfg.port)
            .field("tls", &self.cfg.tls)
            .field("db", &self.cfg.db)
            .finish()
    }
}

impl RedisClient {
    pub fn from_url(url: &str) -> Result<Self, RedisError> {
        let cfg = RedisConfig::parse(url)?;
        Ok(Self {
            cfg,
            pool: Mutex::new(Vec::new()),
            down_until_ms: AtomicU64::new(0),
        })
    }

    pub fn config(&self) -> &RedisConfig {
        &self.cfg
    }

    fn is_in_cooldown(&self) -> bool {
        let until = self.down_until_ms.load(Ordering::Acquire);
        until != 0 && now_epoch_ms() < until
    }

    fn mark_down(&self) {
        self.pool.lock().unwrap_or_else(|e| e.into_inner()).clear();
        self.down_until_ms
            .store(now_epoch_ms().saturating_add(RECONNECT_COOLDOWN_MS), Ordering::Release);
    }

    fn mark_healthy(&self) {
        if self.down_until_ms.load(Ordering::Acquire) != 0 {
            self.down_until_ms.store(0, Ordering::Release);
        }
    }

    fn pop_idle(&self) -> Option<BufStream<RedisStream>> {
        self.pool.lock().unwrap_or_else(|e| e.into_inner()).pop()
    }

    fn push_idle(&self, conn: BufStream<RedisStream>) {
        let mut g = self.pool.lock().unwrap_or_else(|e| e.into_inner());
        if g.len() < MAX_IDLE_CONNS {
            g.push(conn);
        }
    }

    async fn send_and_read(
        conn: &mut BufStream<RedisStream>,
        args: &[&[u8]],
        timeout: Duration,
    ) -> Result<RespValue, RedisError> {
        let frame = encode_resp_command(args);
        tokio::time::timeout(timeout, async {
            conn.write_all(&frame)
                .await
                .map_err(|e| RedisError::Io(e.to_string()))?;
            conn.flush()
                .await
                .map_err(|e| RedisError::Io(e.to_string()))?;
            read_resp_value(conn, 0).await
        })
        .await
        .map_err(|_| RedisError::Io("redis command timeout".to_string()))?
    }

    async fn open_connection(&self) -> Result<BufStream<RedisStream>, RedisError> {
        let tcp = tokio::time::timeout(
            self.cfg.io_timeout,
            TcpStream::connect((self.cfg.host.as_str(), self.cfg.port)),
        )
        .await
        .map_err(|_| RedisError::Io("redis connect timeout".to_string()))?
        .map_err(|e| RedisError::Io(e.to_string()))?;
        let _ = tcp.set_nodelay(true);

        let stream = if self.cfg.tls {
            let tls_cfg = crate::runtime::build_tls_client_config(self.cfg.insecure_tls);
            let server_name = rustls::pki_types::ServerName::try_from(self.cfg.host.clone())
                .map_err(|_| {
                    RedisError::InvalidUrl(format!("invalid TLS server name '{}'", self.cfg.host))
                })?;
            let connector = TlsConnector::from(tls_cfg);
            let tls_stream = tokio::time::timeout(
                self.cfg.io_timeout,
                connector.connect(server_name, tcp),
            )
            .await
            .map_err(|_| RedisError::Io("redis TLS handshake timeout".to_string()))?
            .map_err(|e| RedisError::Io(format!("redis TLS handshake failed: {e}")))?;
            RedisStream::Tls(Box::new(tls_stream))
        } else {
            RedisStream::Plain(tcp)
        };

        let mut conn = BufStream::new(stream);

        // 可选 AUTH（支持 Redis 6+ ACL 用户名密码与传统单密码）
        if let Some(pass) = &self.cfg.password {
            let auth_resp = if let Some(user) = &self.cfg.username {
                Self::send_and_read(
                    &mut conn,
                    &[b"AUTH", user.as_bytes(), pass.as_bytes()],
                    self.cfg.io_timeout,
                )
                .await?
            } else {
                Self::send_and_read(&mut conn, &[b"AUTH", pass.as_bytes()], self.cfg.io_timeout)
                    .await?
            };
            if let RespValue::Error(msg) = auth_resp {
                return Err(RedisError::Server(format!("AUTH failed: {msg}")));
            }
        }

        // 可选 SELECT db
        if self.cfg.db != 0 {
            let db_s = self.cfg.db.to_string();
            let sel_resp = Self::send_and_read(
                &mut conn,
                &[b"SELECT", db_s.as_bytes()],
                self.cfg.io_timeout,
            )
            .await?;
            if let RespValue::Error(msg) = sel_resp {
                return Err(RedisError::Server(format!("SELECT failed: {msg}")));
            }
        }

        Ok(conn)
    }

    /// 执行任意 RESP2 命令；复用池连接遇断线时自动重连重试一次，确认不可达时进入短暂快速降级冷却。
    pub async fn exec(&self, args: &[&[u8]]) -> Result<RespValue, RedisError> {
        if self.is_in_cooldown() {
            return Err(RedisError::Io(
                "redis temporarily unreachable (reconnect cooldown active)".to_string(),
            ));
        }

        let (mut conn, from_pool) = match self.pop_idle() {
            Some(c) => (c, true),
            None => match self.open_connection().await {
                Ok(c) => (c, false),
                Err(e) => {
                    if !matches!(e, RedisError::Server(_)) {
                        self.mark_down();
                    }
                    return Err(e);
                }
            },
        };

        match Self::send_and_read(&mut conn, args, self.cfg.io_timeout).await {
            Ok(RespValue::Error(msg)) => {
                self.mark_healthy();
                self.push_idle(conn);
                Err(RedisError::Server(msg))
            }
            Ok(val) => {
                self.mark_healthy();
                self.push_idle(conn);
                Ok(val)
            }
            Err(first_err) => {
                drop(conn);
                if !from_pool {
                    self.mark_down();
                    return Err(first_err);
                }
                let mut fresh = match self.open_connection().await {
                    Ok(c) => c,
                    Err(e) => {
                        if !matches!(e, RedisError::Server(_)) {
                            self.mark_down();
                        }
                        return Err(e);
                    }
                };
                match Self::send_and_read(&mut fresh, args, self.cfg.io_timeout).await {
                    Ok(RespValue::Error(msg)) => {
                        self.mark_healthy();
                        self.push_idle(fresh);
                        Err(RedisError::Server(msg))
                    }
                    Ok(val) => {
                        self.mark_healthy();
                        self.push_idle(fresh);
                        Ok(val)
                    }
                    Err(e) => {
                        self.mark_down();
                        Err(e)
                    }
                }
            }
        }
    }

    pub async fn ping(&self) -> Result<(), RedisError> {
        let _ = self.exec(&[b"PING"]).await?;
        Ok(())
    }

    pub async fn get(&self, key: &str) -> Result<Option<String>, RedisError> {
        match self.exec(&[b"GET", key.as_bytes()]).await? {
            RespValue::Null => Ok(None),
            RespValue::BulkString(b) => Ok(Some(String::from_utf8_lossy(&b).into_owned())),
            RespValue::SimpleString(s) => Ok(Some(s)),
            other => Err(RedisError::Protocol(format!(
                "unexpected GET reply: {other:?}"
            ))),
        }
    }

    pub async fn setex(&self, key: &str, ttl_secs: u64, val: &str) -> Result<(), RedisError> {
        let ttl_s = ttl_secs.max(1).to_string();
        let _ = self
            .exec(&[b"SETEX", key.as_bytes(), ttl_s.as_bytes(), val.as_bytes()])
            .await?;
        Ok(())
    }

    pub async fn del(&self, key: &str) -> Result<i64, RedisError> {
        match self.exec(&[b"DEL", key.as_bytes()]).await? {
            RespValue::Integer(n) => Ok(n),
            _ => Ok(0),
        }
    }

    pub async fn incr(&self, key: &str) -> Result<i64, RedisError> {
        match self.exec(&[b"INCR", key.as_bytes()]).await? {
            RespValue::Integer(n) => Ok(n),
            other => Err(RedisError::Protocol(format!(
                "unexpected INCR reply: {other:?}"
            ))),
        }
    }

    pub async fn pexpire(&self, key: &str, ttl_ms: u64) -> Result<i64, RedisError> {
        let ms_s = ttl_ms.max(1).to_string();
        match self
            .exec(&[b"PEXPIRE", key.as_bytes(), ms_s.as_bytes()])
            .await?
        {
            RespValue::Integer(n) => Ok(n),
            _ => Ok(0),
        }
    }

    pub async fn pttl(&self, key: &str) -> Result<i64, RedisError> {
        match self.exec(&[b"PTTL", key.as_bytes()]).await? {
            RespValue::Integer(n) => Ok(n),
            _ => Ok(-1),
        }
    }

    pub async fn eval(
        &self,
        script: &str,
        keys: &[&str],
        args: &[&str],
    ) -> Result<RespValue, RedisError> {
        let numkeys = keys.len().to_string();
        let mut cmd: Vec<&[u8]> = Vec::with_capacity(3 + keys.len() + args.len());
        cmd.push(b"EVAL");
        cmd.push(script.as_bytes());
        cmd.push(numkeys.as_bytes());
        for k in keys {
            cmd.push(k.as_bytes());
        }
        for a in args {
            cmd.push(a.as_bytes());
        }
        self.exec(&cmd).await
    }
}

/// 在任意线程上下文（普通 OS 线程、`spawn_blocking` 或 Tokio 工作线程）安全同步等待异步 Future，避免嵌套 `block_on` Panic。
pub fn run_async_blocking<F, T>(fut: F) -> Result<T, RedisError>
where
    F: Future<Output = Result<T, RedisError>> + Send + 'static,
    T: Send + 'static,
{
    let rt = crate::runtime::tokio_rt();
    if let Ok(handle) = tokio::runtime::Handle::try_current() {
        let (tx, rx) = std::sync::mpsc::sync_channel(1);
        rt.spawn(async move {
            let res = fut.await;
            let _ = tx.send(res);
        });
        let recv_res = if handle.runtime_flavor() == tokio::runtime::RuntimeFlavor::MultiThread {
            tokio::task::block_in_place(|| rx.recv())
        } else {
            rx.recv()
        };
        match recv_res {
            Ok(inner) => inner,
            Err(_) => Err(RedisError::Io("redis async task cancelled".to_string())),
        }
    } else {
        rt.block_on(fut)
    }
}

/// 分布式令牌桶限流检查：优先通过 Redis `EVAL` Lua 脚本原子执行；
/// 若对端不支持 `EVAL`（返回 Redis 协议级 `-ERR`），自动降级为 `INCR` + `PEXPIRE` 固定窗口限流；
/// 若网络/连接故障则返回 `Err(RedisError)`，由调用方优雅降级到本地令牌桶。
pub async fn check_distributed_rate_limit(
    client: &RedisClient,
    key: &str,
    rate_per_sec: f64,
    burst: f64,
) -> Result<(bool, u64), RedisError> {
    let eff_rate = rate_per_sec.max(0.001);
    let eff_burst = if burst < 1.0 { eff_rate.max(1.0) } else { burst };
    let now_ms = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0);
    let ttl_ms = (((eff_burst / eff_rate).ceil() as u64).saturating_mul(2000)).max(2000);

    let rate_s = eff_rate.to_string();
    let burst_s = eff_burst.to_string();
    let now_s = now_ms.to_string();
    let ttl_s = ttl_ms.to_string();

    match client
        .eval(TOKEN_BUCKET_LUA, &[key], &[&rate_s, &burst_s, &now_s, &ttl_s])
        .await
    {
        Ok(RespValue::Array(items)) => {
            let allowed = items
                .first()
                .and_then(|v| match v {
                    RespValue::Integer(n) => Some(*n != 0),
                    RespValue::BulkString(b) => Some(String::from_utf8_lossy(b).trim() != "0"),
                    _ => None,
                })
                .unwrap_or(true);
            let retry_ms = items
                .get(1)
                .and_then(|v| match v {
                    RespValue::Integer(n) => Some((*n).max(0) as u64),
                    RespValue::BulkString(b) => String::from_utf8_lossy(b).trim().parse::<u64>().ok(),
                    _ => None,
                })
                .unwrap_or(1000);
            if allowed {
                Ok((true, 0))
            } else {
                Ok((false, ((retry_ms + 999) / 1000).max(1)))
            }
        }
        Ok(RespValue::Integer(n)) => {
            if n != 0 {
                Ok((true, 0))
            } else {
                let retry_secs = (1.0 / eff_rate).ceil().max(1.0) as u64;
                Ok((false, retry_secs))
            }
        }
        Ok(_) => Ok((true, 0)),
        Err(RedisError::Server(_)) => {
            // 服务端在线但不支持 EVAL：自动回退为 INCR + PEXPIRE 分布式窗口计数
            let limit = eff_burst.floor().max(1.0) as i64;
            let window_ms = ((eff_burst / eff_rate) * 1000.0)
                .ceil()
                .clamp(1000.0, 60_000.0) as u64;
            let count = client.incr(key).await?;
            if count == 1 {
                let _ = client.pexpire(key, window_ms).await;
            }
            if count <= limit {
                Ok((true, 0))
            } else {
                let rem_ms = match client.pttl(key).await {
                    Ok(ms) if ms > 0 => ms as u64,
                    _ => window_ms,
                };
                Ok((false, ((rem_ms + 999) / 1000).max(1)))
            }
        }
        Err(e) => Err(e),
    }
}
