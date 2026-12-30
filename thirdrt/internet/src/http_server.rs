//! 基于 hyper/tokio-rustls 的 HTTP/1.1 + HTTP/2 服务器（HTTP服务器）。

use core::convert::Infallible;
use core::ffi::c_void;
use std::collections::HashMap;
use std::fs::File;
use std::io::{BufReader, Read, Seek, SeekFrom, Write};
use std::net::SocketAddr;
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU16, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant, UNIX_EPOCH};

use bytes::Bytes;
use dashmap::DashMap;
use edk::abi::{MDataInf, SDT_BOOL, SDT_NULL};
use flate2::write::GzEncoder;
use flate2::Compression;
use futures_util::stream;
use http::{HeaderName, HeaderValue, StatusCode, Version};
use http_body_util::combinators::BoxBody;
use http_body_util::{BodyExt, Full, StreamBody};
use hyper::body::{Frame, Incoming};
use hyper::service::service_fn;
use hyper::{Request, Response};
use hyper_util::rt::{TokioExecutor, TokioIo};
use hyper_util::server::conn::auto::Builder as AutoConnBuilder;
use tokio::net::TcpListener;
use tokio::sync::{oneshot, watch, Notify};
use tokio_rustls::TlsAcceptor;

use crate::openapi::{generate_openapi_spec, render_openapi_docs_html, OpenApiDocsConfig};
use crate::redis_store::{check_distributed_rate_limit, run_async_blocking, RedisClient};
use crate::runtime::{
    ensure_rustls_provider, insert_http_ctx, match_route_pattern, parse_cookies,
    parse_query_string, remove_http_ctx, snapshot_auto_middlewares, snapshot_auto_routes, tokio_rt,
    HttpRequestInner, HttpResponseInner, PfnAutoRouteThunk, PfnManualRouteHandler,
    RedisSessionBackend, SessionStore, SseStreamInit, UploadedFile,
};

type RespBody = BoxBody<Bytes, Infallible>;

#[derive(Clone)]
pub enum RouteHandler {
    Manual(PfnManualRouteHandler),
    Auto {
        thunk: PfnAutoRouteThunk,
        is_async: bool,
    },
}

#[derive(Clone)]
pub struct RouteDef {
    pub method: String,
    pub pattern: String,
    pub handler: RouteHandler,
    pub tags: String,
}

#[derive(Clone)]
pub enum MiddlewareHandler {
    Manual(PfnManualRouteHandler),
    Auto {
        thunk: PfnAutoRouteThunk,
        is_async: bool,
    },
}

#[derive(Clone)]
pub struct MiddlewareDef {
    pub prefix: String,
    pub handler: MiddlewareHandler,
    pub tags: String,
}

#[derive(Clone)]
pub struct StaticMount {
    pub prefix: String,
    pub root_dir: PathBuf,
    pub index_file: String,
}

#[derive(Clone)]
pub struct CorsConfig {
    pub enabled: bool,
    pub allow_origin: String,
    pub allow_methods: String,
    pub allow_headers: String,
    pub allow_credentials: bool,
}

impl Default for CorsConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            allow_origin: "*".to_string(),
            allow_methods: "GET, POST, PUT, DELETE, PATCH, OPTIONS, HEAD".to_string(),
            allow_headers: "Content-Type, Authorization, X-Requested-With, X-Token".to_string(),
            allow_credentials: false,
        }
    }
}

#[derive(Clone)]
pub struct GzipConfig {
    pub enabled: bool,
    pub min_bytes: usize,
}

impl Default for GzipConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            min_bytes: 1024,
        }
    }
}

#[derive(Clone)]
pub struct SessionConfig {
    pub enabled: bool,
    pub cookie_name: String,
    pub ttl_secs: u64,
}

impl Default for SessionConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            cookie_name: "ESESSIONID".to_string(),
            ttl_secs: 3600,
        }
    }
}

#[derive(Clone)]
pub struct RateLimitConfig {
    pub enabled: bool,
    pub rate_per_sec: f64,
    pub burst: f64,
}

impl Default for RateLimitConfig {
    fn default() -> Self {
        Self {
            enabled: false,
            rate_per_sec: 100.0,
            burst: 200.0,
        }
    }
}

#[derive(Clone)]
pub struct RedisRateLimitConfig {
    pub client: Arc<RedisClient>,
    pub key_prefix: String,
    pub rate_per_sec: f64,
    pub burst: f64,
}

pub struct HttpServerInner {
    pub routes: RwLock<Vec<RouteDef>>,
    pub middlewares: RwLock<Vec<MiddlewareDef>>,
    pub static_mounts: RwLock<Vec<StaticMount>>,
    pub openapi_docs: RwLock<Option<OpenApiDocsConfig>>,
    pub cors: RwLock<CorsConfig>,
    pub gzip: RwLock<GzipConfig>,
    pub session_cfg: RwLock<SessionConfig>,
    pub session_store: Arc<SessionStore>,
    pub rate_limit: RwLock<RateLimitConfig>,
    pub redis_rate_limit: RwLock<Option<RedisRateLimitConfig>>,
    pub rate_buckets: DashMap<String, (f64, Instant)>,
    pub max_body_bytes: AtomicUsize,
    pub code_key: RwLock<String>,
    pub msg_key: RwLock<String>,
    pub data_key: RwLock<String>,
    pub running: AtomicBool,
    pub bound_port: AtomicU16,
    pub active_conns: AtomicUsize,
    pub drain_notify: Notify,
    pub stop_tx: Mutex<Option<watch::Sender<bool>>>,
}

impl HttpServerInner {
    pub fn new() -> Self {
        Self {
            routes: RwLock::new(Vec::new()),
            middlewares: RwLock::new(Vec::new()),
            static_mounts: RwLock::new(Vec::new()),
            openapi_docs: RwLock::new(None),
            cors: RwLock::new(CorsConfig::default()),
            gzip: RwLock::new(GzipConfig::default()),
            session_cfg: RwLock::new(SessionConfig::default()),
            session_store: Arc::new(SessionStore::new()),
            rate_limit: RwLock::new(RateLimitConfig::default()),
            redis_rate_limit: RwLock::new(None),
            rate_buckets: DashMap::new(),
            max_body_bytes: AtomicUsize::new(64 * 1024 * 1024),
            code_key: RwLock::new("code".to_string()),
            msg_key: RwLock::new("msg".to_string()),
            data_key: RwLock::new("data".to_string()),
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            active_conns: AtomicUsize::new(0),
            drain_notify: Notify::new(),
            stop_tx: Mutex::new(None),
        }
    }

    pub fn set_feedback_keys(&self, code: &str, msg: &str, data: &str) {
        if !code.is_empty() {
            *self.code_key.write().unwrap_or_else(|e| e.into_inner()) = code.to_string();
        }
        if !msg.is_empty() {
            *self.msg_key.write().unwrap_or_else(|e| e.into_inner()) = msg.to_string();
        }
        if !data.is_empty() {
            *self.data_key.write().unwrap_or_else(|e| e.into_inner()) = data.to_string();
        }
    }

    pub fn set_max_body_size(&self, bytes: usize) {
        self.max_body_bytes
            .store(bytes.clamp(1024, 1024 * 1024 * 1024), Ordering::Release);
    }

    pub fn enable_cors(
        &self,
        origin: &str,
        methods: &str,
        headers: &str,
        credentials: bool,
    ) {
        let mut c = self.cors.write().unwrap_or_else(|e| e.into_inner());
        c.enabled = true;
        c.allow_origin = if origin.is_empty() { "*".to_string() } else { origin.to_string() };
        if !methods.is_empty() {
            c.allow_methods = methods.to_string();
        }
        if !headers.is_empty() {
            c.allow_headers = headers.to_string();
        }
        c.allow_credentials = credentials;
    }

    pub fn enable_session(&self, cookie_name: &str, ttl_secs: u64) {
        self.session_store.set_redis_backend(None);
        let mut s = self.session_cfg.write().unwrap_or_else(|e| e.into_inner());
        s.enabled = true;
        if !cookie_name.is_empty() {
            s.cookie_name = cookie_name.to_string();
        }
        s.ttl_secs = if ttl_secs == 0 { 3600 } else { ttl_secs };
    }

    pub fn enable_redis_session(
        &self,
        redis_url: &str,
        cookie_name: &str,
        ttl_secs: u64,
        key_prefix: &str,
    ) -> bool {
        let client = match RedisClient::from_url(redis_url) {
            Ok(c) => Arc::new(c),
            Err(err) => {
                eprintln!("[internet][redis-session] invalid Redis URL: {err}");
                return false;
            }
        };

        // 预热校验连通性；若暂时不可达则记录日志并允许以本地 DashMap 降级运行
        let ping_cli = Arc::clone(&client);
        if let Err(err) = run_async_blocking(async move { ping_cli.ping().await }) {
            eprintln!(
                "[internet][redis-session] initial Redis PING failed (fallback to local DashMap active): {err}"
            );
        }

        let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
        let eff_prefix = if key_prefix.is_empty() {
            "esess:".to_string()
        } else {
            key_prefix.to_string()
        };

        {
            let mut s = self.session_cfg.write().unwrap_or_else(|e| e.into_inner());
            s.enabled = true;
            if !cookie_name.is_empty() {
                s.cookie_name = cookie_name.to_string();
            }
            s.ttl_secs = eff_ttl;
        }
        self.session_store.set_redis_backend(Some(RedisSessionBackend {
            client,
            key_prefix: eff_prefix,
            default_ttl_secs: eff_ttl,
        }));
        true
    }

    pub fn enable_gzip(&self, enabled: bool, min_bytes: usize) {
        let mut g = self.gzip.write().unwrap_or_else(|e| e.into_inner());
        g.enabled = enabled;
        g.min_bytes = min_bytes.max(64);
    }

    pub fn enable_rate_limit(&self, rate_per_sec: f64, burst: f64) {
        *self
            .redis_rate_limit
            .write()
            .unwrap_or_else(|e| e.into_inner()) = None;
        let mut rl = self.rate_limit.write().unwrap_or_else(|e| e.into_inner());
        if rate_per_sec <= 0.0 {
            rl.enabled = false;
        } else {
            rl.enabled = true;
            rl.rate_per_sec = rate_per_sec;
            rl.burst = if burst < 1.0 { rate_per_sec.max(1.0) } else { burst };
        }
        self.rate_buckets.clear();
    }

    pub fn enable_redis_rate_limit(
        &self,
        redis_url: &str,
        rate_per_sec: f64,
        burst: f64,
        key_prefix: &str,
    ) -> bool {
        if rate_per_sec <= 0.0 {
            *self
                .redis_rate_limit
                .write()
                .unwrap_or_else(|e| e.into_inner()) = None;
            let mut rl = self.rate_limit.write().unwrap_or_else(|e| e.into_inner());
            rl.enabled = false;
            self.rate_buckets.clear();
            return true;
        }

        let client = match RedisClient::from_url(redis_url) {
            Ok(c) => Arc::new(c),
            Err(err) => {
                eprintln!("[internet][redis-ratelimit] invalid Redis URL: {err}");
                return false;
            }
        };

        let ping_cli = Arc::clone(&client);
        if let Err(err) = run_async_blocking(async move { ping_cli.ping().await }) {
            eprintln!(
                "[internet][redis-ratelimit] initial Redis PING failed (fallback to local limiter active): {err}"
            );
        }

        let eff_burst = if burst < 1.0 {
            rate_per_sec.max(1.0)
        } else {
            burst
        };
        let eff_prefix = if key_prefix.is_empty() {
            "erl:".to_string()
        } else {
            key_prefix.to_string()
        };

        *self
            .redis_rate_limit
            .write()
            .unwrap_or_else(|e| e.into_inner()) = Some(RedisRateLimitConfig {
            client,
            key_prefix: eff_prefix,
            rate_per_sec,
            burst: eff_burst,
        });
        {
            let mut rl = self.rate_limit.write().unwrap_or_else(|e| e.into_inner());
            rl.enabled = true;
            rl.rate_per_sec = rate_per_sec;
            rl.burst = eff_burst;
        }
        self.rate_buckets.clear();
        true
    }

    pub fn generate_openapi_json(
        &self,
        title: &str,
        version: &str,
        description: &str,
        server_url: &str,
    ) -> String {
        let routes = self.routes.read().unwrap_or_else(|e| e.into_inner()).clone();
        let mws = self
            .middlewares
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone();
        let code_k = self.code_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let msg_k = self.msg_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let data_k = self.data_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        generate_openapi_spec(
            &routes,
            &mws,
            title,
            version,
            description,
            server_url,
            &code_k,
            &msg_k,
            &data_k,
        )
    }

    pub fn mount_openapi_docs(
        &self,
        doc_path: &str,
        title: &str,
        version: &str,
        description: &str,
    ) -> bool {
        let cfg = OpenApiDocsConfig::new(doc_path, title, version, description);
        *self.openapi_docs.write().unwrap_or_else(|e| e.into_inner()) = Some(cfg);
        true
    }

    pub fn mount_static_dir(&self, prefix: &str, local_dir: &str, index_file: &str) -> bool {
        let root = PathBuf::from(local_dir);
        if !root.is_dir() {
            return false;
        }
        let mut norm_prefix = prefix.trim().to_string();
        if !norm_prefix.starts_with('/') {
            norm_prefix.insert(0, '/');
        }
        while norm_prefix.len() > 1 && norm_prefix.ends_with('/') {
            norm_prefix.pop();
        }
        let idx = if index_file.is_empty() {
            "index.html".to_string()
        } else {
            index_file.to_string()
        };
        let mut mounts = self.static_mounts.write().unwrap_or_else(|e| e.into_inner());
        mounts.push(StaticMount {
            prefix: norm_prefix,
            root_dir: root,
            index_file: idx,
        });
        // Sort longest prefix first
        mounts.sort_by(|a, b| b.prefix.len().cmp(&a.prefix.len()));
        true
    }

    pub fn add_manual_route(
        &self,
        method: &str,
        pattern: &str,
        handler: PfnManualRouteHandler,
        tags: &str,
    ) {
        let mut routes = self.routes.write().unwrap_or_else(|e| e.into_inner());
        routes.push(RouteDef {
            method: method.to_ascii_uppercase(),
            pattern: pattern.to_string(),
            handler: RouteHandler::Manual(handler),
            tags: tags.to_string(),
        });
    }

    pub fn add_middleware(&self, handler: PfnManualRouteHandler, prefix: &str) {
        let mut mws = self.middlewares.write().unwrap_or_else(|e| e.into_inner());
        mws.push(MiddlewareDef {
            prefix: prefix.to_string(),
            handler: MiddlewareHandler::Manual(handler),
            tags: String::new(),
        });
    }

    pub fn mount_auto_routes(&self) -> usize {
        self.mount_auto_routes_filtered(None)
    }

    pub fn mount_auto_routes_by_tag(&self, tag: &str) -> usize {
        if tag.trim().is_empty() {
            self.mount_auto_routes_filtered(None)
        } else {
            self.mount_auto_routes_filtered(Some(tag.trim()))
        }
    }

    fn mount_auto_routes_filtered(&self, tag_filter: Option<&str>) -> usize {
        let matches_tag = |tags: &str| -> bool {
            let Some(wanted) = tag_filter else {
                return true;
            };
            tags.split(|c| c == ',' || c == '|' || c == ';' || c == ' ')
                .any(|t| t.trim().eq_ignore_ascii_case(wanted))
        };

        let auto = snapshot_auto_routes();
        let mut routes = self.routes.write().unwrap_or_else(|e| e.into_inner());
        let mut added = 0usize;
        for entry in auto {
            if !matches_tag(&entry.tags) {
                continue;
            }
            let dup = routes.iter().any(|r| {
                r.method == entry.method
                    && r.pattern == entry.pattern
                    && matches!(r.handler, RouteHandler::Auto { thunk, .. } if thunk as usize == entry.thunk as usize)
            });
            if !dup {
                routes.push(RouteDef {
                    method: entry.method,
                    pattern: entry.pattern,
                    handler: RouteHandler::Auto {
                        thunk: entry.thunk,
                        is_async: entry.is_async,
                    },
                    tags: entry.tags,
                });
                added += 1;
            }
        }
        drop(routes);

        // Also mount auto-middlewares collected by compiler `@中间件`
        let auto_mws = snapshot_auto_middlewares();
        let mut mws = self.middlewares.write().unwrap_or_else(|e| e.into_inner());
        for entry in auto_mws {
            if !entry.tags.is_empty() && !matches_tag(&entry.tags) {
                continue;
            }
            let dup = mws.iter().any(|m| {
                m.prefix == entry.prefix
                    && matches!(m.handler, MiddlewareHandler::Auto { thunk, .. } if thunk as usize == entry.thunk as usize)
            });
            if !dup {
                mws.push(MiddlewareDef {
                    prefix: entry.prefix,
                    handler: MiddlewareHandler::Auto {
                        thunk: entry.thunk,
                        is_async: entry.is_async,
                    },
                    tags: entry.tags,
                });
            }
        }
        added
    }

    pub fn route_count(&self) -> usize {
        self.routes.read().unwrap_or_else(|e| e.into_inner()).len()
    }

    pub fn start(self: &Arc<Self>, port: u16, host: &str, auto_mount: bool) -> bool {
        self.start_internal(port, host, auto_mount, None)
    }

    pub fn start_https(
        self: &Arc<Self>,
        port: u16,
        cert_pem_path: &str,
        key_pem_path: &str,
        host: &str,
        auto_mount: bool,
    ) -> bool {
        ensure_rustls_provider();
        let Ok(acceptor) = load_tls_acceptor(cert_pem_path, key_pem_path) else {
            return false;
        };
        self.start_internal(port, host, auto_mount, Some(acceptor))
    }

    fn start_internal(
        self: &Arc<Self>,
        port: u16,
        host: &str,
        auto_mount: bool,
        tls: Option<TlsAcceptor>,
    ) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        if auto_mount {
            self.mount_auto_routes();
        }
        let bind_host = if host.is_empty() { "0.0.0.0" } else { host };
        let addr = format!("{bind_host}:{port}");
        let rt = tokio_rt();
        let listener = match rt.block_on(TcpListener::bind(&addr)) {
            Ok(l) => l,
            Err(_) => return false,
        };
        let actual_port = listener.local_addr().map(|a| a.port()).unwrap_or(port);
        self.bound_port.store(actual_port, Ordering::Release);
        self.running.store(true, Ordering::Release);

        let (stop_tx, mut stop_rx) = watch::channel(false);
        *self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()) = Some(stop_tx);

        let server = Arc::clone(self);
        rt.spawn(async move {
            loop {
                tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                    }
                    accepted = listener.accept() => {
                        match accepted {
                            Ok((stream, peer)) => {
                                let _ = stream.set_nodelay(true);
                                let srv = Arc::clone(&server);
                                let tls_clone = tls.clone();
                                tokio::spawn(async move {
                                    srv.active_conns.fetch_add(1, Ordering::AcqRel);
                                    serve_connection(Arc::clone(&srv), stream, peer, tls_clone).await;
                                    if srv.active_conns.fetch_sub(1, Ordering::AcqRel) == 1 {
                                        srv.drain_notify.notify_waiters();
                                    }
                                });
                            }
                            Err(_) => break,
                        }
                    }
                }
            }
            server.running.store(false, Ordering::Release);
        });
        true
    }

    pub fn stop(&self) -> bool {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
            true
        } else {
            false
        }
    }

    pub fn graceful_stop(&self, timeout_ms: u64) -> bool {
        let had_tx = self.stop();
        if self.active_conns.load(Ordering::Acquire) == 0 {
            return had_tx;
        }
        let dur = Duration::from_millis(timeout_ms.max(50));
        let _ = tokio_rt().block_on(async {
            let deadline = Instant::now() + dur;
            while self.active_conns.load(Ordering::Acquire) > 0 {
                let Some(rem) = deadline.checked_duration_since(Instant::now()) else {
                    break;
                };
                let _ = tokio::time::timeout(rem, self.drain_notify.notified()).await;
            }
        });
        had_tx
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn port(&self) -> u16 {
        self.bound_port.load(Ordering::Acquire)
    }

    fn check_rate_limit(&self, ip: &str) -> bool {
        let cfg = self.rate_limit.read().unwrap_or_else(|e| e.into_inner()).clone();
        if !cfg.enabled {
            return true;
        }
        let now = Instant::now();
        let mut entry = self
            .rate_buckets
            .entry(ip.to_string())
            .or_insert_with(|| (cfg.burst, now));
        let elapsed = now.duration_since(entry.1).as_secs_f64();
        let tokens = (entry.0 + elapsed * cfg.rate_per_sec).min(cfg.burst);
        entry.1 = now;
        if tokens >= 1.0 {
            entry.0 = tokens - 1.0;
            true
        } else {
            entry.0 = tokens;
            false
        }
    }

    async fn check_rate_limit_async(&self, ip: &str) -> (bool, u64) {
        let redis_cfg = self
            .redis_rate_limit
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone();
        if let Some(rcfg) = redis_cfg {
            let key = format!("{}{}", rcfg.key_prefix, ip);
            match check_distributed_rate_limit(&rcfg.client, &key, rcfg.rate_per_sec, rcfg.burst)
                .await
            {
                Ok(res) => return res,
                Err(err) => {
                    eprintln!(
                        "[internet][redis-ratelimit] Redis unavailable, falling back to local rate limiter: {err}"
                    );
                }
            }
        }
        (self.check_rate_limit(ip), 1)
    }
}

impl Drop for HttpServerInner {
    fn drop(&mut self) {
        self.stop();
    }
}

pub fn generate_self_signed_cert(
    hosts_csv: &str,
    cert_out_path: &str,
    key_out_path: &str,
) -> Result<(String, String), String> {
    let sans: Vec<String> = if hosts_csv.trim().is_empty() {
        vec!["localhost".to_string(), "127.0.0.1".to_string()]
    } else {
        hosts_csv
            .split(|c| c == ',' || c == ';' || c == ' ')
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
            .collect()
    };
    let ck = rcgen::generate_simple_self_signed(sans).map_err(|e| e.to_string())?;
    let cert_pem = ck.cert.pem();
    let key_pem = ck.key_pair.serialize_pem();
    if !cert_out_path.is_empty() {
        std::fs::write(cert_out_path, &cert_pem).map_err(|e| e.to_string())?;
    }
    if !key_out_path.is_empty() {
        std::fs::write(key_out_path, &key_pem).map_err(|e| e.to_string())?;
    }
    Ok((cert_pem, key_pem))
}

fn load_tls_acceptor(cert_path: &str, key_path: &str) -> Result<TlsAcceptor, String> {
    let cert_file = File::open(cert_path).map_err(|e| e.to_string())?;
    let mut cert_reader = BufReader::new(cert_file);
    let certs: Vec<_> = rustls_pemfile::certs(&mut cert_reader)
        .collect::<Result<_, _>>()
        .map_err(|e| e.to_string())?;
    if certs.is_empty() {
        return Err("empty certificate PEM".to_string());
    }

    let key_file = File::open(key_path).map_err(|e| e.to_string())?;
    let mut key_reader = BufReader::new(key_file);
    let key = rustls_pemfile::private_key(&mut key_reader)
        .map_err(|e| e.to_string())?
        .ok_or_else(|| "no private key found in PEM".to_string())?;

    let mut cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)
        .map_err(|e| e.to_string())?;
    cfg.alpn_protocols = vec![b"h2".to_vec(), b"http/1.1".to_vec()];
    Ok(TlsAcceptor::from(Arc::new(cfg)))
}

async fn serve_connection(
    server: Arc<HttpServerInner>,
    stream: tokio::net::TcpStream,
    peer: SocketAddr,
    tls: Option<TlsAcceptor>,
) {
    let svc = service_fn(move |req: Request<Incoming>| {
        let srv = Arc::clone(&server);
        async move { Ok::<_, Infallible>(handle_hyper_request(srv, req, peer).await) }
    });

    if let Some(acceptor) = tls {
        let Ok(tls_stream) = acceptor.accept(stream).await else {
            return;
        };
        let io = TokioIo::new(tls_stream);
        let _ = AutoConnBuilder::new(TokioExecutor::new())
            .serve_connection(io, svc)
            .await;
    } else {
        let io = TokioIo::new(stream);
        let _ = AutoConnBuilder::new(TokioExecutor::new())
            .serve_connection(io, svc)
            .await;
    }
}

fn route_specificity_score(method: &str, pattern: &str) -> (u8, u8, usize, usize) {
    let exact_method = if method != "ANY" && method != "*" { 1u8 } else { 0u8 };
    let mut has_wildcard = false;
    let mut static_segs = 0usize;
    let mut total_segs = 0usize;
    for seg in pattern.split('/').filter(|s| !s.is_empty()) {
        if seg == "*" || seg == "**" || seg.starts_with('*') {
            has_wildcard = true;
            break;
        }
        total_segs += 1;
        let is_param = (seg.starts_with(':') && seg.len() > 1)
            || (seg.starts_with('{') && seg.ends_with('}') && seg.len() > 2);
        if !is_param {
            static_segs += 1;
        }
    }
    let no_wildcard = if has_wildcard { 0u8 } else { 1u8 };
    (exact_method, no_wildcard, static_segs, total_segs)
}

fn version_label(v: Version) -> String {
    match v {
        Version::HTTP_09 => "HTTP/0.9".to_string(),
        Version::HTTP_10 => "HTTP/1.0".to_string(),
        Version::HTTP_11 => "HTTP/1.1".to_string(),
        Version::HTTP_2 => "HTTP/2.0".to_string(),
        Version::HTTP_3 => "HTTP/3.0".to_string(),
        _ => "HTTP/1.1".to_string(),
    }
}

fn apply_cors_headers(
    headers: &mut Vec<(String, String)>,
    cors: &CorsConfig,
    req_origin: &str,
) {
    if !cors.enabled {
        return;
    }
    let origin_val = if cors.allow_origin == "*" && cors.allow_credentials && !req_origin.is_empty() {
        req_origin.to_string()
    } else {
        cors.allow_origin.clone()
    };
    let set_if_missing = |hdrs: &mut Vec<(String, String)>, k: &str, v: &str| {
        if !hdrs.iter().any(|(ek, _)| ek.eq_ignore_ascii_case(k)) {
            hdrs.push((k.to_string(), v.to_string()));
        }
    };
    set_if_missing(headers, "Access-Control-Allow-Origin", &origin_val);
    set_if_missing(headers, "Access-Control-Allow-Methods", &cors.allow_methods);
    set_if_missing(headers, "Access-Control-Allow-Headers", &cors.allow_headers);
    if cors.allow_credentials {
        set_if_missing(headers, "Access-Control-Allow-Credentials", "true");
    }
}

fn build_hyper_response(
    status: u16,
    headers: Vec<(String, String)>,
    body: RespBody,
) -> Response<RespBody> {
    let mut builder = Response::builder()
        .status(StatusCode::from_u16(status).unwrap_or(StatusCode::OK));
    for (k, v) in headers {
        if let (Ok(hn), Ok(hv)) = (
            HeaderName::from_bytes(k.as_bytes()),
            HeaderValue::from_str(&v),
        ) {
            builder = builder.header(hn, hv);
        }
    }
    builder
        .body(body)
        .unwrap_or_else(|_| Response::new(Full::new(Bytes::new()).boxed()))
}

async fn handle_hyper_request(
    server: Arc<HttpServerInner>,
    hyper_req: Request<Incoming>,
    peer: SocketAddr,
) -> Response<RespBody> {
    let method = hyper_req.method().as_str().to_ascii_uppercase();
    let version = version_label(hyper_req.version());
    let path = hyper_req.uri().path().to_string();
    let raw_query = hyper_req.uri().query().unwrap_or("").to_string();

    let mut headers = HashMap::new();
    for (k, v) in hyper_req.headers() {
        if let Ok(s) = v.to_str() {
            let key = k.as_str().to_ascii_lowercase();
            headers
                .entry(key)
                .and_modify(|existing: &mut String| {
                    existing.push_str(", ");
                    existing.push_str(s);
                })
                .or_insert_with(|| s.to_string());
        }
    }

    let req_origin = headers.get("origin").cloned().unwrap_or_default();
    let accept_encoding = headers.get("accept-encoding").cloned().unwrap_or_default();
    let if_none_match = headers.get("if-none-match").cloned().unwrap_or_default();
    let range_hdr = headers.get("range").cloned().unwrap_or_default();

    // CORS preflight OPTIONS fast-path
    let cors_cfg = server.cors.read().unwrap_or_else(|e| e.into_inner()).clone();
    if cors_cfg.enabled && method == "OPTIONS" && headers.contains_key("access-control-request-method") {
        let mut hdrs = Vec::new();
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        hdrs.push(("Access-Control-Max-Age".to_string(), "86400".to_string()));
        return build_hyper_response(204, hdrs, Full::new(Bytes::new()).boxed());
    }

    // Build basic client IP for rate limiting before reading body
    let client_ip = headers
        .get("x-forwarded-for")
        .and_then(|s| s.split(',').next())
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .or_else(|| headers.get("x-real-ip").map(|s| s.trim().to_string()).filter(|s| !s.is_empty()))
        .unwrap_or_else(|| peer.ip().to_string());

    let (allowed, retry_after) = server.check_rate_limit_async(&client_ip).await;
    if !allowed {
        let mut hdrs = vec![
            ("Content-Type".to_string(), "text/plain; charset=utf-8".to_string()),
            ("Retry-After".to_string(), retry_after.max(1).to_string()),
        ];
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        return build_hyper_response(
            429,
            hdrs,
            Full::new(Bytes::from_static(b"429 Too Many Requests")).boxed(),
        );
    }

    // OpenAPI 3.0.3 Spec (/openapi.json) & Interactive Docs Viewer (<doc_path>)
    if method == "GET" || method == "HEAD" {
        let oa_opt = server
            .openapi_docs
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone();
        if let Some(oa) = oa_opt {
            if path == oa.spec_path {
                let spec_json = server.generate_openapi_json(
                    &oa.title,
                    &oa.version,
                    &oa.description,
                    "",
                );
                let body_bytes = spec_json.into_bytes();
                let mut hdrs = vec![
                    ("Content-Type".to_string(), "application/json; charset=utf-8".to_string()),
                    ("Cache-Control".to_string(), "no-cache".to_string()),
                ];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                if method == "HEAD" {
                    hdrs.push(("Content-Length".to_string(), body_bytes.len().to_string()));
                    return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
                }
                return build_hyper_response(200, hdrs, Full::new(Bytes::from(body_bytes)).boxed());
            }
            let doc_trailing = if oa.doc_path == "/" {
                "/".to_string()
            } else {
                format!("{}/", oa.doc_path)
            };
            if path == oa.doc_path || path == doc_trailing {
                let html = render_openapi_docs_html(&oa.title, &oa.spec_path);
                let body_bytes = html.into_bytes();
                let mut hdrs = vec![
                    ("Content-Type".to_string(), "text/html; charset=utf-8".to_string()),
                    ("Cache-Control".to_string(), "no-cache".to_string()),
                ];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                if method == "HEAD" {
                    hdrs.push(("Content-Length".to_string(), body_bytes.len().to_string()));
                    return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
                }
                return build_hyper_response(200, hdrs, Full::new(Bytes::from(body_bytes)).boxed());
            }
        }
    }

    // Read body up to max_body_bytes
    let max_body = server.max_body_bytes.load(Ordering::Acquire);
    let body_bytes = match collect_body_limited(hyper_req.into_body(), max_body).await {
        Ok(b) => b,
        Err(_) => {
            let mut hdrs = vec![("Content-Type".to_string(), "text/plain; charset=utf-8".to_string())];
            apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
            return build_hyper_response(
                413,
                hdrs,
                Full::new(Bytes::from_static(b"413 Payload Too Large")).boxed(),
            );
        }
    };

    let query_params = parse_query_string(&raw_query);
    let cookies = headers
        .get("cookie")
        .map(|v| parse_cookies(v))
        .unwrap_or_default();

    let mut form_params = HashMap::new();
    let mut files = Vec::new();
    if let Some(ct) = headers.get("content-type").cloned() {
        let ct_low = ct.to_ascii_lowercase();
        if ct_low.contains("application/x-www-form-urlencoded") {
            form_params = parse_query_string(&String::from_utf8_lossy(&body_bytes));
        } else if ct_low.contains("multipart/form-data") {
            if let Ok(boundary) = multer::parse_boundary(&ct) {
                parse_multipart(&body_bytes, boundary, &mut form_params, &mut files).await;
            }
        }
    }

    let sess_cfg = server.session_cfg.read().unwrap_or_else(|e| e.into_inner()).clone();
    let mut req_data = HttpRequestInner {
        method,
        path,
        raw_query,
        version,
        path_params: HashMap::new(),
        query_params,
        form_params,
        files,
        headers,
        cookies,
        body: body_bytes,
        remote_addr: peer.to_string(),
        attrs: RwLock::new(HashMap::new()),
        session_store: if sess_cfg.enabled {
            Some(Arc::clone(&server.session_store))
        } else {
            None
        },
        session_cookie_name: sess_cfg.cookie_name.clone(),
        session_ttl_secs: sess_cfg.ttl_secs,
        session_id: RwLock::new(String::new()),
        session_created: AtomicBool::new(false),
        session_destroyed: AtomicBool::new(false),
    };

    // Route matching (specificity scored)
    let matched = {
        let routes = server.routes.read().unwrap_or_else(|e| e.into_inner());
        let mut best: Option<((u8, u8, usize, usize), RouteDef, HashMap<String, String>)> = None;
        for r in routes.iter() {
            if r.method != "ANY" && r.method != "*" && r.method != req_data.method {
                continue;
            }
            if let Some(params) = match_route_pattern(&r.pattern, &req_data.path) {
                let score = route_specificity_score(&r.method, &r.pattern);
                if best.as_ref().map(|(s, _, _)| score > *s).unwrap_or(true) {
                    best = Some((score, r.clone(), params));
                }
            }
        }
        best.map(|(_, r, p)| (r, p))
    };

    // Fallback to static directory mounts on GET / HEAD if no dynamic route matched
    if matched.is_none() && (req_data.method == "GET" || req_data.method == "HEAD") {
        if let Some(file_path) = resolve_static_file(&server, &req_data.path) {
            return build_file_http_response(
                &file_path,
                "",
                &if_none_match,
                &range_hdr,
                req_data.method == "HEAD",
                &cors_cfg,
                &req_origin,
                Vec::new(),
            );
        }
    }

    let code_k = server.code_key.read().unwrap_or_else(|e| e.into_inner()).clone();
    let msg_k = server.msg_key.read().unwrap_or_else(|e| e.into_inner()).clone();
    let data_k = server.data_key.read().unwrap_or_else(|e| e.into_inner()).clone();
    let resp = Arc::new(HttpResponseInner::new(&code_k, &msg_k, &data_k));

    let Some((route, path_params)) = matched else {
        let mut hdrs = vec![("Content-Type".to_string(), "text/plain; charset=utf-8".to_string())];
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        return build_hyper_response(
            404,
            hdrs,
            Full::new(Bytes::from_static(b"404 Not Found")).boxed(),
        );
    };

    req_data.path_params = path_params;
    let req = Arc::new(req_data);

    // Attach SSE notifier so handler can upgrade to live Server-Sent Events streaming at any point!
    let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
    resp.attach_sse_notifier(sse_init_tx);

    let mws: Vec<MiddlewareDef> = {
        let g = server.middlewares.read().unwrap_or_else(|e| e.into_inner());
        g.iter()
            .filter(|m| m.prefix.is_empty() || req.path.starts_with(&m.prefix))
            .cloned()
            .collect()
    };

    let req_exec = Arc::clone(&req);
    let resp_exec = Arc::clone(&resp);
    let handler_join = tokio::spawn(async move {
        // 1. Run middlewares in registration order (Manual + Auto sync/@异步)
        for mw in mws {
            match mw.handler {
                MiddlewareHandler::Manual(func) => {
                    let rc = Arc::clone(&req_exec);
                    let rsc = Arc::clone(&resp_exec);
                    let _ = tokio::task::spawn_blocking(move || {
                        let req_ptr = Arc::as_ptr(&rc) as isize;
                        let resp_ptr = Arc::as_ptr(&rsc) as isize;
                        func(req_ptr, resp_ptr);
                    })
                    .await;
                }
                MiddlewareHandler::Auto { thunk, is_async } => {
                    let ctx_id = insert_http_ctx(Arc::clone(&req_exec), Arc::clone(&resp_exec));
                    if !is_async {
                        let _ = tokio::task::spawn_blocking(move || {
                            let _ = thunk(ctx_id);
                        })
                        .await;
                    } else {
                        let task_id = thunk(ctx_id);
                        if task_id > 0 {
                            await_krnln_middleware_task(task_id, &resp_exec).await;
                        }
                    }
                    remove_http_ctx(ctx_id);
                }
            }
            let stop = {
                let st = resp_exec.state.lock().unwrap_or_else(|e| e.into_inner());
                st.written || st.aborted
            };
            if stop {
                break;
            }
        }

        // 2. Run matched route handler if middleware didn't short-circuit
        let stop = {
            let st = resp_exec.state.lock().unwrap_or_else(|e| e.into_inner());
            st.written || st.aborted
        };
        if !stop {
            match route.handler {
                RouteHandler::Manual(func) => {
                    let rc = Arc::clone(&req_exec);
                    let rsc = Arc::clone(&resp_exec);
                    let _ = tokio::task::spawn_blocking(move || {
                        let req_ptr = Arc::as_ptr(&rc) as isize;
                        let resp_ptr = Arc::as_ptr(&rsc) as isize;
                        func(req_ptr, resp_ptr);
                    })
                    .await;
                }
                RouteHandler::Auto { thunk, is_async } => {
                    let ctx_id = insert_http_ctx(Arc::clone(&req_exec), Arc::clone(&resp_exec));
                    if !is_async {
                        let _ = tokio::task::spawn_blocking(move || {
                            let _ = thunk(ctx_id);
                        })
                        .await;
                    } else {
                        let task_id = thunk(ctx_id);
                        if task_id > 0 {
                            await_krnln_task_and_write_resp(task_id, &resp_exec).await;
                        }
                    }
                    remove_http_ctx(ctx_id);
                }
            }
        }
        // Automatically close SSE channel when handler returns
        resp_exec.end_sse();
    });

    // Wait for EITHER SSE stream start OR full handler completion!
    tokio::pin!(handler_join);
    tokio::pin!(sse_init_rx);
    let sse_started = tokio::select! {
        res = &mut sse_init_rx => res.ok(),
        _ = &mut handler_join => None,
    };

    if let Some(sse) = sse_started {
        let mut hdrs = sse.headers;
        append_session_cookie_if_needed(&req, &mut hdrs);
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        let chunk_stream = stream::unfold(sse.rx, |mut rx| async move {
            rx.recv()
                .await
                .map(|bytes| (Ok::<Frame<Bytes>, Infallible>(Frame::data(bytes)), rx))
        });
        let body = StreamBody::new(chunk_stream).boxed();
        return build_hyper_response(sse.status, hdrs, body);
    }

    // Normal buffered or file response
    let (status, mut hdrs, mut body, file_spec) = {
        let mut st = resp.state.lock().unwrap_or_else(|e| e.into_inner());
        (
            st.status,
            core::mem::take(&mut st.headers),
            core::mem::take(&mut st.body),
            st.file_response.take(),
        )
    };

    append_session_cookie_if_needed(&req, &mut hdrs);

    if let Some(spec) = file_spec {
        return build_file_http_response(
            Path::new(&spec.path),
            &spec.download_name,
            &if_none_match,
            &range_hdr,
            req.method == "HEAD",
            &cors_cfg,
            &req_origin,
            hdrs,
        );
    }

    apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);

    // Optional Gzip compression
    let gzip_cfg = server.gzip.read().unwrap_or_else(|e| e.into_inner()).clone();
    if gzip_cfg.enabled
        && body.len() >= gzip_cfg.min_bytes
        && accept_encoding.to_ascii_lowercase().contains("gzip")
        && !hdrs.iter().any(|(k, _)| k.eq_ignore_ascii_case("content-encoding"))
    {
        let ct = hdrs
            .iter()
            .find(|(k, _)| k.eq_ignore_ascii_case("content-type"))
            .map(|(_, v)| v.to_ascii_lowercase())
            .unwrap_or_default();
        let compressible = ct.is_empty()
            || ct.starts_with("text/")
            || ct.contains("json")
            || ct.contains("javascript")
            || ct.contains("xml")
            || ct.contains("svg");
        if compressible {
            let mut enc = GzEncoder::new(Vec::new(), Compression::fast());
            if enc.write_all(&body).is_ok() {
                if let Ok(compressed) = enc.finish() {
                    if compressed.len() < body.len() {
                        body = compressed;
                        hdrs.push(("Content-Encoding".to_string(), "gzip".to_string()));
                        hdrs.push(("Vary".to_string(), "Accept-Encoding".to_string()));
                    }
                }
            }
        }
    }

    if req.method == "HEAD" {
        hdrs.push(("Content-Length".to_string(), body.len().to_string()));
        return build_hyper_response(status, hdrs, Full::new(Bytes::new()).boxed());
    }

    build_hyper_response(status, hdrs, Full::new(Bytes::from(body)).boxed())
}

fn append_session_cookie_if_needed(req: &HttpRequestInner, hdrs: &mut Vec<(String, String)>) {
    if req.session_store.is_none() {
        return;
    }
    if req.session_destroyed.load(Ordering::Acquire) {
        hdrs.push((
            "Set-Cookie".to_string(),
            format!("{}=; Path=/; Max-Age=0; HttpOnly", req.session_cookie_name),
        ));
    } else if req.session_created.load(Ordering::Acquire) {
        let sid = req.session_id.read().unwrap_or_else(|e| e.into_inner()).clone();
        if !sid.is_empty() {
            hdrs.push((
                "Set-Cookie".to_string(),
                format!(
                    "{}={}; Path=/; Max-Age={}; HttpOnly; SameSite=Lax",
                    req.session_cookie_name, sid, req.session_ttl_secs
                ),
            ));
        }
    }
}

async fn collect_body_limited(mut incoming: Incoming, limit: usize) -> Result<Vec<u8>, ()> {
    let mut out = Vec::new();
    while let Some(frame_res) = incoming.frame().await {
        let frame = frame_res.map_err(|_| ())?;
        if let Ok(data) = frame.into_data() {
            if out.len().saturating_add(data.len()) > limit {
                return Err(());
            }
            out.extend_from_slice(&data);
        }
    }
    Ok(out)
}

async fn parse_multipart(
    body: &[u8],
    boundary: String,
    form_params: &mut HashMap<String, String>,
    files: &mut Vec<UploadedFile>,
) {
    let owned = Bytes::copy_from_slice(body);
    let body_stream = stream::once(async move { Ok::<Bytes, std::io::Error>(owned) });
    let mut mp = multer::Multipart::new(body_stream, boundary);
    while let Ok(Some(field)) = mp.next_field().await {
        let name = field.name().unwrap_or("").to_string();
        let file_name = field.file_name().map(|s| s.to_string());
        let content_type = field
            .content_type()
            .map(|m| m.to_string())
            .unwrap_or_else(|| "application/octet-stream".to_string());
        if let Some(fname) = file_name {
            if let Ok(bytes) = field.bytes().await {
                files.push(UploadedFile {
                    field_name: name,
                    file_name: fname,
                    content_type,
                    data: bytes.to_vec(),
                });
            }
        } else if let Ok(txt) = field.text().await {
            if !name.is_empty() {
                form_params.insert(name, txt);
            }
        }
    }
}

fn resolve_static_file(server: &HttpServerInner, req_path: &str) -> Option<PathBuf> {
    let mounts = server.static_mounts.read().unwrap_or_else(|e| e.into_inner());
    if mounts.is_empty() {
        return None;
    }
    let decoded = crate::runtime::percent_decode(req_path);
    for m in mounts.iter() {
        let rel = if m.prefix == "/" {
            decoded.trim_start_matches('/')
        } else if let Some(rest) = decoded.strip_prefix(&m.prefix) {
            if rest.is_empty() {
                ""
            } else if let Some(r) = rest.strip_prefix('/') {
                r
            } else {
                continue;
            }
        } else {
            continue;
        };

        // Strict path traversal guard
        let mut safe_rel = PathBuf::new();
        let mut bad = false;
        for comp in Path::new(rel).components() {
            match comp {
                Component::Normal(p) => safe_rel.push(p),
                Component::CurDir => {}
                Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                    bad = true;
                    break;
                }
            }
        }
        if bad {
            continue;
        }
        let mut candidate = m.root_dir.join(&safe_rel);
        if candidate.is_dir() {
            candidate = candidate.join(&m.index_file);
        }
        if candidate.is_file() {
            if let (Ok(canon_root), Ok(canon_file)) = (
                std::fs::canonicalize(&m.root_dir),
                std::fs::canonicalize(&candidate),
            ) {
                if canon_file.starts_with(&canon_root) {
                    return Some(canon_file);
                }
            }
        }
    }
    None
}

#[allow(clippy::too_many_arguments)]
fn build_file_http_response(
    file_path: &Path,
    download_name: &str,
    if_none_match: &str,
    range_hdr: &str,
    head_only: bool,
    cors_cfg: &CorsConfig,
    req_origin: &str,
    mut extra_hdrs: Vec<(String, String)>,
) -> Response<RespBody> {
    let Ok(meta) = std::fs::metadata(file_path) else {
        let mut hdrs = vec![("Content-Type".to_string(), "text/plain; charset=utf-8".to_string())];
        apply_cors_headers(&mut hdrs, cors_cfg, req_origin);
        return build_hyper_response(404, hdrs, Full::new(Bytes::from_static(b"404 Not Found")).boxed());
    };
    let total_len = meta.len();
    let mtime_secs = meta
        .modified()
        .ok()
        .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let etag = format!("\"{:x}-{:x}\"", total_len, mtime_secs);

    let mime = mime_guess::from_path(file_path)
        .first_or_octet_stream()
        .essence_str()
        .to_string();
    let ct = if mime.starts_with("text/") || mime == "application/javascript" || mime == "application/json" {
        format!("{mime}; charset=utf-8")
    } else {
        mime
    };

    if !extra_hdrs.iter().any(|(k, _)| k.eq_ignore_ascii_case("content-type")) {
        extra_hdrs.push(("Content-Type".to_string(), ct));
    }
    extra_hdrs.push(("ETag".to_string(), etag.clone()));
    extra_hdrs.push(("Accept-Ranges".to_string(), "bytes".to_string()));
    if !download_name.is_empty() {
        let safe_name = download_name.replace(['"', '\r', '\n'], "_");
        extra_hdrs.push((
            "Content-Disposition".to_string(),
            format!("attachment; filename=\"{safe_name}\""),
        ));
    }
    apply_cors_headers(&mut extra_hdrs, cors_cfg, req_origin);

    // ETag / 304 Not Modified
    if !if_none_match.is_empty() && if_none_match.trim() == etag {
        return build_hyper_response(304, extra_hdrs, Full::new(Bytes::new()).boxed());
    }

    // Parse optional Range header: `bytes=start-end`
    if let Some((start, end)) = parse_byte_range(range_hdr, total_len) {
        let slice_len = (end - start + 1) as usize;
        extra_hdrs.push((
            "Content-Range".to_string(),
            format!("bytes {start}-{end}/{total_len}"),
        ));
        extra_hdrs.push(("Content-Length".to_string(), slice_len.to_string()));
        if head_only {
            return build_hyper_response(206, extra_hdrs, Full::new(Bytes::new()).boxed());
        }
        let mut buf = vec![0u8; slice_len];
        if let Ok(mut f) = File::open(file_path) {
            if f.seek(SeekFrom::Start(start)).is_ok() && f.read_exact(&mut buf).is_ok() {
                return build_hyper_response(206, extra_hdrs, Full::new(Bytes::from(buf)).boxed());
            }
        }
        return build_hyper_response(
            500,
            extra_hdrs,
            Full::new(Bytes::from_static(b"500 Read Error")).boxed(),
        );
    }

    extra_hdrs.push(("Content-Length".to_string(), total_len.to_string()));
    if head_only {
        return build_hyper_response(200, extra_hdrs, Full::new(Bytes::new()).boxed());
    }
    match std::fs::read(file_path) {
        Ok(data) => build_hyper_response(200, extra_hdrs, Full::new(Bytes::from(data)).boxed()),
        Err(_) => build_hyper_response(
            500,
            extra_hdrs,
            Full::new(Bytes::from_static(b"500 Read Error")).boxed(),
        ),
    }
}

fn parse_byte_range(hdr: &str, total: u64) -> Option<(u64, u64)> {
    if total == 0 {
        return None;
    }
    let rest = hdr.trim().strip_prefix("bytes=")?;
    let first = rest.split(',').next()?.trim();
    let (s_part, e_part) = first.split_once('-')?;
    if s_part.is_empty() {
        let suffix: u64 = e_part.parse().ok()?;
        if suffix == 0 {
            return None;
        }
        let start = total.saturating_sub(suffix);
        return Some((start, total - 1));
    }
    let start: u64 = s_part.parse().ok()?;
    if start >= total {
        return None;
    }
    let end = if e_part.is_empty() {
        total - 1
    } else {
        e_part.parse::<u64>().ok()?.min(total - 1)
    };
    if end < start {
        return None;
    }
    Some((start, end))
}

/// Zero-OS-thread-blocking bridge from `ert` async route task -> Tokio `oneshot`.
async fn await_krnln_task_and_write_resp(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    let (tx, rx) = oneshot::channel::<()>();
    struct CallbackCtx {
        tx: Option<oneshot::Sender<()>>,
        resp: Arc<HttpResponseInner>,
    }
    let boxed = Box::new(CallbackCtx {
        tx: Some(tx),
        resp: Arc::clone(resp),
    });
    let raw = Box::into_raw(boxed) as *mut c_void;

    unsafe extern "C" fn on_task_done(tid: i64, user: *mut c_void) {
        if user.is_null() {
            return;
        }
        let mut ctx = Box::from_raw(user as *mut CallbackCtx);
        if let Some(avt2) = edk::host::async_vtable().as_ref() {
            let mut handled_err = false;
            if (avt2.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
                let mut err = edk::abi::ErrorInfoData::zeroed();
                if (avt2.take_error)(tid, &mut err) != 0 {
                    let ecode = { err.code };
                    let emsg = if err.msg.is_null() {
                        String::new()
                    } else {
                        let s = core::ffi::CStr::from_ptr(err.msg)
                            .to_string_lossy()
                            .into_owned();
                        edk::host::free(err.msg as *mut c_void);
                        s
                    };
                    if !err.source.is_null() {
                        edk::host::free(err.source as *mut c_void);
                    }
                    if !err.trace.is_null() {
                        edk::host::free(err.trace as *mut c_void);
                    }
                    let status = if (400..=599).contains(&ecode) {
                        ecode as u16
                    } else {
                        500u16
                    };
                    let body = serde_json::json!({
                        "code": ecode,
                        "error": emsg,
                    })
                    .to_string();
                    ctx.resp.set_status(status);
                    ctx.resp.write_json(&body);
                    handled_err = true;
                }
            }
            if !handled_err {
                let mut val = MDataInf::zeroed();
                if (avt2.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
                    ctx.resp.write_return_mdata_if_unwritten(&val);
                    let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
                    if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                        edk::host::free(val.value.text_ptr as *mut c_void);
                    } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                        edk::host::free(val.value.bin_ptr as *mut c_void);
                    } else if base == edk::abi::JSON_DATA_TYPE && !val.value.compound_data.is_null()
                    {
                        if let Some(jvt) = edk::host::json_vtable().as_ref() {
                            let box_ptr = val.value.compound_data as *mut edk::abi::JsonBox;
                            if !(*box_ptr).handle.is_null() {
                                (jvt.release)((*box_ptr).handle);
                            }
                        }
                        edk::host::free(val.value.compound_data);
                    }
                }
            }
        }
        if let Some(tx) = ctx.tx.take() {
            let _ = tx.send(());
        }
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_task_done, raw) };
    if already_done != 0 {
        unsafe { on_task_done(task_id, raw) };
    } else {
        let _ = rx.await;
    }
    unsafe { (avt.release_task)(task_id) };
}

/// Zero-OS-thread-blocking bridge for `@异步 = 真` `@中间件` handlers.
/// If the async middleware resolves to `SDT_BOOL == false`, marks `resp` aborted.
async fn await_krnln_middleware_task(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    let (tx, rx) = oneshot::channel::<()>();
    struct MwCbCtx {
        tx: Option<oneshot::Sender<()>>,
        resp: Arc<HttpResponseInner>,
    }
    let boxed = Box::new(MwCbCtx {
        tx: Some(tx),
        resp: Arc::clone(resp),
    });
    let raw = Box::into_raw(boxed) as *mut c_void;

    unsafe extern "C" fn on_mw_done(tid: i64, user: *mut c_void) {
        if user.is_null() {
            return;
        }
        let mut ctx = Box::from_raw(user as *mut MwCbCtx);
        if let Some(avt2) = edk::host::async_vtable().as_ref() {
            let mut handled_err = false;
            if (avt2.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
                let mut err = edk::abi::ErrorInfoData::zeroed();
                if (avt2.take_error)(tid, &mut err) != 0 {
                    let ecode = { err.code };
                    let emsg = if err.msg.is_null() {
                        String::new()
                    } else {
                        let s = core::ffi::CStr::from_ptr(err.msg)
                            .to_string_lossy()
                            .into_owned();
                        edk::host::free(err.msg as *mut c_void);
                        s
                    };
                    if !err.source.is_null() {
                        edk::host::free(err.source as *mut c_void);
                    }
                    if !err.trace.is_null() {
                        edk::host::free(err.trace as *mut c_void);
                    }
                    let status = if (400..=599).contains(&ecode) {
                        ecode as u16
                    } else {
                        500u16
                    };
                    let body = serde_json::json!({
                        "code": ecode,
                        "error": emsg,
                    })
                    .to_string();
                    ctx.resp.set_status(status);
                    ctx.resp.write_json(&body);
                    ctx.resp.mark_aborted();
                    handled_err = true;
                }
            }
            if !handled_err {
                let mut val = MDataInf::zeroed();
                if (avt2.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
                    let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
                    if base == SDT_BOOL && val.value.bool_val == 0 {
                        ctx.resp.mark_aborted();
                    } else if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                        edk::host::free(val.value.text_ptr as *mut c_void);
                    } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                        edk::host::free(val.value.bin_ptr as *mut c_void);
                    }
                }
            }
        }
        if let Some(tx) = ctx.tx.take() {
            let _ = tx.send(());
        }
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_mw_done, raw) };
    if already_done != 0 {
        unsafe { on_mw_done(task_id, raw) };
    } else {
        let _ = rx.await;
    }
    unsafe { (avt.release_task)(task_id) };
}
