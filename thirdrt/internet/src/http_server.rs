//! 基于 hyper/tokio-rustls 的 HTTP/1.1 + HTTP/2 服务器（HTTP服务器）。

use core::convert::Infallible;
use core::ffi::c_void;
use std::borrow::Cow;
use std::collections::HashMap;
use std::fs::File;
use std::io::{BufReader, Read, Seek, SeekFrom, Write};
use std::net::SocketAddr;
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU16, AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::{Duration, Instant, UNIX_EPOCH};

use bytes::Bytes;
use dashmap::DashMap;
use edk::abi::{MDataInf, SDT_BOOL, SDT_NULL};
use flate2::write::GzEncoder;
use flate2::Compression;
use futures_util::stream;
use http::header::{CACHE_CONTROL, CONTENT_LENGTH, CONTENT_TYPE};
use http::{HeaderName, HeaderValue, Method, StatusCode, Version};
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
    ensure_rustls_provider, insert_http_ctx, match_route_pattern, parse_query_string,
    remove_http_ctx, snapshot_auto_middlewares, snapshot_auto_routes, tokio_rt, HttpRequestInner,
    HttpResponseInner, PfnAutoRouteThunk, PfnManualRouteHandler, RedisSessionBackend, SessionStore,
    SseStreamInit, UploadedFile,
};

type RespBody = BoxBody<Bytes, Infallible>;

#[derive(Clone, Copy)]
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
    pub canon_root: PathBuf,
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
    pub exact_routes: RwLock<HashMap<String, Vec<(Method, RouteHandler)>>>,
    pub has_dynamic_routes: AtomicBool,
    pub routes_version: AtomicU64,
    pub middlewares: RwLock<Vec<MiddlewareDef>>,
    pub has_middlewares: AtomicBool,
    pub static_mounts: RwLock<Vec<StaticMount>>,
    pub has_static_mounts: AtomicBool,
    pub openapi_docs: RwLock<Option<OpenApiDocsConfig>>,
    pub openapi_enabled: AtomicBool,
    pub openapi_spec_cache: RwLock<Option<(u64, Bytes)>>,
    pub cors: RwLock<CorsConfig>,
    pub cors_enabled: AtomicBool,
    pub gzip: RwLock<GzipConfig>,
    pub gzip_enabled: AtomicBool,
    pub session_cfg: RwLock<SessionConfig>,
    pub session_enabled: AtomicBool,
    pub session_store: Arc<SessionStore>,
    pub rate_limit: RwLock<RateLimitConfig>,
    pub rate_limit_enabled: AtomicBool,
    pub redis_rate_limit: RwLock<Option<RedisRateLimitConfig>>,
    pub rate_buckets: DashMap<String, (f64, Instant)>,
    pub max_body_bytes: AtomicUsize,
    pub code_key: RwLock<String>,
    pub msg_key: RwLock<String>,
    pub data_key: RwLock<String>,
    pub custom_feedback_keys: AtomicBool,
    pub running: AtomicBool,
    pub bound_port: AtomicU16,
    pub active_conns: AtomicUsize,
    pub drain_notify: Notify,
    pub stop_tx: Mutex<Option<watch::Sender<bool>>>,
}

#[inline]
fn normalize_exact_path(path: &str) -> &str {
    if path.len() <= 1 {
        return if path.is_empty() { "/" } else { path };
    }
    let trimmed = path.trim_end_matches('/');
    if trimmed.is_empty() {
        "/"
    } else {
        trimmed
    }
}

fn is_exact_static_pattern(pattern: &str) -> bool {
    if !pattern.starts_with('/') {
        return false;
    }
    for seg in pattern.split('/').filter(|s| !s.is_empty()) {
        if seg.starts_with(':')
            || seg.starts_with('*')
            || (seg.starts_with('{') && seg.ends_with('}') && seg.len() > 2)
        {
            return false;
        }
    }
    true
}

impl HttpServerInner {
    pub fn new() -> Self {
        Self {
            routes: RwLock::new(Vec::new()),
            exact_routes: RwLock::new(HashMap::new()),
            has_dynamic_routes: AtomicBool::new(false),
            routes_version: AtomicU64::new(1),
            middlewares: RwLock::new(Vec::new()),
            has_middlewares: AtomicBool::new(false),
            static_mounts: RwLock::new(Vec::new()),
            has_static_mounts: AtomicBool::new(false),
            openapi_docs: RwLock::new(None),
            openapi_enabled: AtomicBool::new(false),
            openapi_spec_cache: RwLock::new(None),
            cors: RwLock::new(CorsConfig::default()),
            cors_enabled: AtomicBool::new(false),
            gzip: RwLock::new(GzipConfig::default()),
            gzip_enabled: AtomicBool::new(false),
            session_cfg: RwLock::new(SessionConfig::default()),
            session_enabled: AtomicBool::new(false),
            session_store: Arc::new(SessionStore::new()),
            rate_limit: RwLock::new(RateLimitConfig::default()),
            rate_limit_enabled: AtomicBool::new(false),
            redis_rate_limit: RwLock::new(None),
            rate_buckets: DashMap::new(),
            max_body_bytes: AtomicUsize::new(64 * 1024 * 1024),
            code_key: RwLock::new("code".to_string()),
            msg_key: RwLock::new("msg".to_string()),
            data_key: RwLock::new("data".to_string()),
            custom_feedback_keys: AtomicBool::new(false),
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            active_conns: AtomicUsize::new(0),
            drain_notify: Notify::new(),
            stop_tx: Mutex::new(None),
        }
    }

    fn index_route(&self, method: &str, pattern: &str, handler: RouteHandler) {
        if method != "ANY" && method != "*" && is_exact_static_pattern(pattern) {
            if let Ok(m) = Method::from_bytes(method.as_bytes()) {
                let norm = normalize_exact_path(pattern).to_string();
                let mut exact = self.exact_routes.write().unwrap_or_else(|e| e.into_inner());
                let list = exact.entry(norm).or_default();
                if !list.iter().any(|(em, _)| em == &m) {
                    list.push((m, handler));
                }
                return;
            }
        }
        self.has_dynamic_routes.store(true, Ordering::Release);
    }

    pub fn set_feedback_keys(&self, code: &str, msg: &str, data: &str) {
        if !code.is_empty() {
            *self.code_key.write().unwrap_or_else(|e| e.into_inner()) = code.to_string();
            self.custom_feedback_keys.store(true, Ordering::Release);
        }
        if !msg.is_empty() {
            *self.msg_key.write().unwrap_or_else(|e| e.into_inner()) = msg.to_string();
            self.custom_feedback_keys.store(true, Ordering::Release);
        }
        if !data.is_empty() {
            *self.data_key.write().unwrap_or_else(|e| e.into_inner()) = data.to_string();
            self.custom_feedback_keys.store(true, Ordering::Release);
        }
        self.routes_version.fetch_add(1, Ordering::Release);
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
        self.cors_enabled.store(true, Ordering::Release);
    }

    pub fn enable_session(&self, cookie_name: &str, ttl_secs: u64) {
        self.session_store.set_redis_backend(None);
        let mut s = self.session_cfg.write().unwrap_or_else(|e| e.into_inner());
        s.enabled = true;
        if !cookie_name.is_empty() {
            s.cookie_name = cookie_name.to_string();
        }
        s.ttl_secs = if ttl_secs == 0 { 3600 } else { ttl_secs };
        self.session_enabled.store(true, Ordering::Release);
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
        self.session_enabled.store(true, Ordering::Release);
        true
    }

    pub fn enable_gzip(&self, enabled: bool, min_bytes: usize) {
        let mut g = self.gzip.write().unwrap_or_else(|e| e.into_inner());
        g.enabled = enabled;
        g.min_bytes = min_bytes.max(64);
        self.gzip_enabled.store(enabled, Ordering::Release);
    }

    pub fn enable_rate_limit(&self, rate_per_sec: f64, burst: f64) {
        *self
            .redis_rate_limit
            .write()
            .unwrap_or_else(|e| e.into_inner()) = None;
        let mut rl = self.rate_limit.write().unwrap_or_else(|e| e.into_inner());
        if rate_per_sec <= 0.0 {
            rl.enabled = false;
            self.rate_limit_enabled.store(false, Ordering::Release);
        } else {
            rl.enabled = true;
            rl.rate_per_sec = rate_per_sec;
            rl.burst = if burst < 1.0 { rate_per_sec.max(1.0) } else { burst };
            self.rate_limit_enabled.store(true, Ordering::Release);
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
            self.rate_limit_enabled.store(false, Ordering::Release);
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
        self.rate_limit_enabled.store(true, Ordering::Release);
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
        self.openapi_enabled.store(true, Ordering::Release);
        self.routes_version.fetch_add(1, Ordering::Release);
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
        let canon_root = std::fs::canonicalize(&root).unwrap_or_else(|_| root.clone());
        let mut mounts = self.static_mounts.write().unwrap_or_else(|e| e.into_inner());
        mounts.push(StaticMount {
            prefix: norm_prefix,
            root_dir: root,
            canon_root,
            index_file: idx,
        });
        // Sort longest prefix first
        mounts.sort_by(|a, b| b.prefix.len().cmp(&a.prefix.len()));
        self.has_static_mounts.store(true, Ordering::Release);
        true
    }

    pub fn add_manual_route(
        &self,
        method: &str,
        pattern: &str,
        handler: PfnManualRouteHandler,
        tags: &str,
    ) {
        let up_method = method.to_ascii_uppercase();
        let rh = RouteHandler::Manual(handler);
        {
            let mut routes = self.routes.write().unwrap_or_else(|e| e.into_inner());
            routes.push(RouteDef {
                method: up_method.clone(),
                pattern: pattern.to_string(),
                handler: rh,
                tags: tags.to_string(),
            });
        }
        self.index_route(&up_method, pattern, rh);
        self.routes_version.fetch_add(1, Ordering::Release);
    }

    pub fn add_middleware(&self, handler: PfnManualRouteHandler, prefix: &str) {
        let mut mws = self.middlewares.write().unwrap_or_else(|e| e.into_inner());
        mws.push(MiddlewareDef {
            prefix: prefix.to_string(),
            handler: MiddlewareHandler::Manual(handler),
            tags: String::new(),
        });
        self.has_middlewares.store(true, Ordering::Release);
        self.routes_version.fetch_add(1, Ordering::Release);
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
        let mut added = 0usize;
        let mut to_index: Vec<(String, String, RouteHandler)> = Vec::new();
        {
            let mut routes = self.routes.write().unwrap_or_else(|e| e.into_inner());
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
                    let rh = RouteHandler::Auto {
                        thunk: entry.thunk,
                        is_async: entry.is_async,
                    };
                    to_index.push((entry.method.clone(), entry.pattern.clone(), rh));
                    routes.push(RouteDef {
                        method: entry.method,
                        pattern: entry.pattern,
                        handler: rh,
                        tags: entry.tags,
                    });
                    added += 1;
                }
            }
        }
        for (m, pat, rh) in to_index {
            self.index_route(&m, &pat, rh);
        }
        if added > 0 {
            self.routes_version.fetch_add(1, Ordering::Release);
        }

        // Also mount auto-middlewares collected by compiler `@中间件`
        let auto_mws = snapshot_auto_middlewares();
        let mut mws = self.middlewares.write().unwrap_or_else(|e| e.into_inner());
        let mut mw_added = false;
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
                mw_added = true;
            }
        }
        if !mws.is_empty() {
            self.has_middlewares.store(true, Ordering::Release);
        }
        if mw_added {
            self.routes_version.fetch_add(1, Ordering::Release);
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

fn version_label(v: Version) -> &'static str {
    match v {
        Version::HTTP_09 => "HTTP/0.9",
        Version::HTTP_10 => "HTTP/1.0",
        Version::HTTP_11 => "HTTP/1.1",
        Version::HTTP_2 => "HTTP/2.0",
        Version::HTTP_3 => "HTTP/3.0",
        _ => "HTTP/1.1",
    }
}

fn apply_cors_headers(
    headers: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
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
    let set_if_missing = |hdrs: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
                          k: &'static str,
                          v: Cow<'static, str>| {
        if !hdrs.iter().any(|(ek, _)| ek.eq_ignore_ascii_case(k)) {
            hdrs.push((Cow::Borrowed(k), v));
        }
    };
    set_if_missing(headers, "Access-Control-Allow-Origin", Cow::Owned(origin_val));
    set_if_missing(
        headers,
        "Access-Control-Allow-Methods",
        Cow::Owned(cors.allow_methods.clone()),
    );
    set_if_missing(
        headers,
        "Access-Control-Allow-Headers",
        Cow::Owned(cors.allow_headers.clone()),
    );
    if cors.allow_credentials {
        set_if_missing(
            headers,
            "Access-Control-Allow-Credentials",
            Cow::Borrowed("true"),
        );
    }
}

#[inline]
fn fast_header_name(k: &str) -> Option<HeaderName> {
    if k == "Content-Type" || k.eq_ignore_ascii_case("content-type") {
        return Some(CONTENT_TYPE);
    }
    if k == "Cache-Control" || k.eq_ignore_ascii_case("cache-control") {
        return Some(CACHE_CONTROL);
    }
    if k == "Content-Length" || k.eq_ignore_ascii_case("content-length") {
        return Some(CONTENT_LENGTH);
    }
    HeaderName::from_bytes(k.as_bytes()).ok()
}

#[inline]
fn fast_header_value(v: &str) -> Option<HeaderValue> {
    match v {
        "application/json; charset=utf-8" => Some(HeaderValue::from_static("application/json; charset=utf-8")),
        "text/plain" => Some(HeaderValue::from_static("text/plain")),
        "text/plain; charset=utf-8" => Some(HeaderValue::from_static("text/plain; charset=utf-8")),
        "text/html; charset=utf-8" => Some(HeaderValue::from_static("text/html; charset=utf-8")),
        "no-cache" => Some(HeaderValue::from_static("no-cache")),
        "bytes" => Some(HeaderValue::from_static("bytes")),
        "gzip" => Some(HeaderValue::from_static("gzip")),
        "Accept-Encoding" => Some(HeaderValue::from_static("Accept-Encoding")),
        other => HeaderValue::from_str(other).ok(),
    }
}

fn build_hyper_response(
    status: u16,
    headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    body: RespBody,
) -> Response<RespBody> {
    let mut resp = Response::new(body);
    *resp.status_mut() = StatusCode::from_u16(status).unwrap_or(StatusCode::OK);
    let hmap = resp.headers_mut();
    for (k, v) in headers {
        if let (Some(hn), Some(hv)) = (fast_header_name(k.as_ref()), fast_header_value(v.as_ref()))
        {
            hmap.append(hn, hv);
        }
    }
    resp
}

async fn handle_hyper_request(
    server: Arc<HttpServerInner>,
    hyper_req: Request<Incoming>,
    peer: SocketAddr,
) -> Response<RespBody> {
    let (parts, incoming) = hyper_req.into_parts();
    let version = version_label(parts.version);
    let is_get = parts.method == Method::GET;
    let is_head = parts.method == Method::HEAD;
    let is_get_or_head = is_get || is_head;

    let cors_enabled = server.cors_enabled.load(Ordering::Acquire);
    let cors_cfg = if cors_enabled {
        server.cors.read().unwrap_or_else(|e| e.into_inner()).clone()
    } else {
        CorsConfig::default()
    };
    let req_origin = if cors_enabled {
        parts
            .headers
            .get(http::header::ORIGIN)
            .and_then(|v| v.to_str().ok())
            .unwrap_or("")
            .to_string()
    } else {
        String::new()
    };

    // CORS preflight OPTIONS fast-path
    if cors_cfg.enabled
        && parts.method == Method::OPTIONS
        && parts.headers.contains_key("access-control-request-method")
    {
        let mut hdrs = Vec::with_capacity(5);
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        hdrs.push((
            Cow::Borrowed("Access-Control-Max-Age"),
            Cow::Borrowed("86400"),
        ));
        return build_hyper_response(204, hdrs, Full::new(Bytes::new()).boxed());
    }

    // Rate limit fast-path (skip IP allocation & lock when disabled)
    if server.rate_limit_enabled.load(Ordering::Acquire) {
        let client_ip = parts
            .headers
            .get("x-forwarded-for")
            .and_then(|v| v.to_str().ok())
            .and_then(|s| s.split(',').next())
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
            .or_else(|| {
                parts
                    .headers
                    .get("x-real-ip")
                    .and_then(|v| v.to_str().ok())
                    .map(|s| s.trim().to_string())
                    .filter(|s| !s.is_empty())
            })
            .unwrap_or_else(|| peer.ip().to_string());

        let (allowed, retry_after) = server.check_rate_limit_async(&client_ip).await;
        if !allowed {
            let mut hdrs = vec![
                (
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("text/plain; charset=utf-8"),
                ),
                (
                    Cow::Borrowed("Retry-After"),
                    Cow::Owned(retry_after.max(1).to_string()),
                ),
            ];
            apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
            return build_hyper_response(
                429,
                hdrs,
                Full::new(Bytes::from_static(b"429 Too Many Requests")).boxed(),
            );
        }
    }

    let path_str = parts.uri.path();

    // OpenAPI 3.0.3 Spec (/openapi.json) & Interactive Docs Viewer (<doc_path>)
    // Zero-allocation check on non-matching paths!
    if is_get_or_head && server.openapi_enabled.load(Ordering::Acquire) {
        let oa_match = {
            let guard = server.openapi_docs.read().unwrap_or_else(|e| e.into_inner());
            match guard.as_ref() {
                Some(oa) if path_str == oa.spec_path => 1u8,
                Some(oa) if path_str == oa.doc_path || path_str == oa.doc_path_trailing => 2u8,
                _ => 0u8,
            }
        };
        if oa_match == 1 {
            let ver = server.routes_version.load(Ordering::Acquire);
            let cached = server
                .openapi_spec_cache
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .as_ref()
                .and_then(|(v, b)| if *v == ver { Some(b.clone()) } else { None });
            let body_bytes = match cached {
                Some(b) => b,
                None => {
                    let oa = server
                        .openapi_docs
                        .read()
                        .unwrap_or_else(|e| e.into_inner())
                        .clone();
                    if let Some(oa) = oa {
                        let spec_json = server.generate_openapi_json(
                            &oa.title,
                            &oa.version,
                            &oa.description,
                            "",
                        );
                        let b = Bytes::from(spec_json.into_bytes());
                        *server
                            .openapi_spec_cache
                            .write()
                            .unwrap_or_else(|e| e.into_inner()) = Some((ver, b.clone()));
                        b
                    } else {
                        Bytes::from_static(b"{}")
                    }
                }
            };
            let mut hdrs = vec![
                (
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("application/json; charset=utf-8"),
                ),
                (Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache")),
            ];
            apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
            if is_head {
                hdrs.push((
                    Cow::Borrowed("Content-Length"),
                    Cow::Owned(body_bytes.len().to_string()),
                ));
                return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
            }
            return build_hyper_response(200, hdrs, Full::new(body_bytes).boxed());
        } else if oa_match == 2 {
            let oa = server
                .openapi_docs
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .clone();
            if let Some(oa) = oa {
                let html = render_openapi_docs_html(&oa.title, &oa.spec_path);
                let body_bytes = html.into_bytes();
                let mut hdrs = vec![
                    (
                        Cow::Borrowed("Content-Type"),
                        Cow::Borrowed("text/html; charset=utf-8"),
                    ),
                    (Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache")),
                ];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                if is_head {
                    hdrs.push((
                        Cow::Borrowed("Content-Length"),
                        Cow::Owned(body_bytes.len().to_string()),
                    ));
                    return build_hyper_response(200, hdrs, Full::new(Bytes::new()).boxed());
                }
                return build_hyper_response(200, hdrs, Full::new(Bytes::from(body_bytes)).boxed());
            }
        }
    }

    // Route matching BEFORE constructing HttpRequestInner:
    // 1. O(1) exact static route lookup (zero-alloc & zero match_route_pattern calls)
    let norm_path = normalize_exact_path(path_str);
    let mut matched: Option<(RouteHandler, HashMap<String, String>)> = {
        let exact = server.exact_routes.read().unwrap_or_else(|e| e.into_inner());
        exact.get(norm_path).and_then(|list| {
            list.iter()
                .find(|(m, _)| *m == parts.method)
                .map(|(_, h)| (*h, HashMap::new()))
        })
    };

    // 2. Fallback to dynamic / wildcard / ANY route scan only when needed (also handle non-normalized `//` paths)
    if matched.is_none()
        && (server.has_dynamic_routes.load(Ordering::Acquire) || path_str.contains("//"))
    {
        let method_str = parts.method.as_str();
        let routes = server.routes.read().unwrap_or_else(|e| e.into_inner());
        let mut best: Option<((u8, u8, usize, usize), RouteHandler, HashMap<String, String>)> =
            None;
        for r in routes.iter() {
            if r.method != "ANY" && r.method != "*" && r.method != method_str {
                continue;
            }
            if let Some(params) = match_route_pattern(&r.pattern, path_str) {
                let score = route_specificity_score(&r.method, &r.pattern);
                if best.as_ref().map(|(s, _, _)| score > *s).unwrap_or(true) {
                    best = Some((score, r.handler, params));
                }
            }
        }
        matched = best.map(|(_, h, p)| (h, p));
    }

    // Fallback to static directory mounts on GET / HEAD if no dynamic route matched
    if matched.is_none() && is_get_or_head && server.has_static_mounts.load(Ordering::Acquire) {
        if let Some(file_path) = resolve_static_file(&server, path_str) {
            let if_none_match = parts
                .headers
                .get(http::header::IF_NONE_MATCH)
                .and_then(|v| v.to_str().ok())
                .unwrap_or("");
            let range_hdr = parts
                .headers
                .get(http::header::RANGE)
                .and_then(|v| v.to_str().ok())
                .unwrap_or("");
            return build_file_http_response(
                &file_path,
                "",
                if_none_match,
                range_hdr,
                is_head,
                &cors_cfg,
                &req_origin,
                Vec::new(),
            );
        }
    }

    let Some((route_handler, path_params)) = matched else {
        let mut hdrs = vec![(
            Cow::Borrowed("Content-Type"),
            Cow::Borrowed("text/plain; charset=utf-8"),
        )];
        apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
        return build_hyper_response(
            404,
            hdrs,
            Full::new(Bytes::from_static(b"404 Not Found")).boxed(),
        );
    };

    // Read body up to max_body_bytes (skip async body drain on bodyless GET/HEAD)
    let has_body_hdr = parts.headers.contains_key(CONTENT_LENGTH)
        || parts.headers.contains_key(http::header::TRANSFER_ENCODING);
    let body_bytes = if is_get_or_head && !has_body_hdr {
        Vec::new()
    } else {
        let max_body = server.max_body_bytes.load(Ordering::Acquire);
        match collect_body_limited(incoming, max_body).await {
            Ok(b) => b,
            Err(_) => {
                let mut hdrs = vec![(
                    Cow::Borrowed("Content-Type"),
                    Cow::Borrowed("text/plain; charset=utf-8"),
                )];
                apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);
                return build_hyper_response(
                    413,
                    hdrs,
                    Full::new(Bytes::from_static(b"413 Payload Too Large")).boxed(),
                );
            }
        }
    };

    let query_params = match parts.uri.query() {
        Some(q) if !q.is_empty() => parse_query_string(q),
        _ => HashMap::new(),
    };

    let mut form_params = HashMap::new();
    let mut files = Vec::new();
    if !body_bytes.is_empty() {
        if let Some(ct) = parts
            .headers
            .get(CONTENT_TYPE)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.to_string())
        {
            let ct_low = ct.to_ascii_lowercase();
            if ct_low.contains("application/x-www-form-urlencoded") {
                form_params = parse_query_string(&String::from_utf8_lossy(&body_bytes));
            } else if ct_low.contains("multipart/form-data") {
                if let Ok(boundary) = multer::parse_boundary(&ct) {
                    parse_multipart(&body_bytes, boundary, &mut form_params, &mut files).await;
                }
            }
        }
    }

    let (session_store_opt, session_cookie_name, session_ttl_secs) =
        if server.session_enabled.load(Ordering::Acquire) {
            let sess_cfg = server
                .session_cfg
                .read()
                .unwrap_or_else(|e| e.into_inner())
                .clone();
            if sess_cfg.enabled {
                (
                    Some(Arc::clone(&server.session_store)),
                    Cow::Owned(sess_cfg.cookie_name),
                    sess_cfg.ttl_secs,
                )
            } else {
                (None, Cow::Borrowed("ESESSIONID"), 0)
            }
        } else {
            (None, Cow::Borrowed("ESESSIONID"), 0)
        };

    let req = Arc::new(HttpRequestInner {
        method: parts.method,
        uri: parts.uri,
        version,
        path_params,
        query_params,
        form_params,
        files,
        headers: parts.headers,
        cookies_cache: OnceLock::new(),
        body: body_bytes,
        peer_addr: Some(peer),
        attrs: RwLock::new(HashMap::new()),
        session_store: session_store_opt,
        session_cookie_name,
        session_ttl_secs,
        session_id: RwLock::new(String::new()),
        session_created: AtomicBool::new(false),
        session_destroyed: AtomicBool::new(false),
    });

    let resp = if server.custom_feedback_keys.load(Ordering::Acquire) {
        let code_k = server.code_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let msg_k = server.msg_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        let data_k = server.data_key.read().unwrap_or_else(|e| e.into_inner()).clone();
        Arc::new(HttpResponseInner::new(&code_k, &msg_k, &data_k))
    } else {
        Arc::new(HttpResponseInner::new_default_keys())
    };

    let mws: Vec<MiddlewareDef> = if server.has_middlewares.load(Ordering::Acquire) {
        let req_path = req.path();
        let g = server.middlewares.read().unwrap_or_else(|e| e.into_inner());
        g.iter()
            .filter(|m| m.prefix.is_empty() || req_path.starts_with(&m.prefix))
            .cloned()
            .collect()
    } else {
        Vec::new()
    };

    let sse_started: Option<SseStreamInit> = if mws.is_empty() {
        // Fast-paths without middleware: avoid redundant outer tokio::spawn and SSE oneshot allocation!
        match route_handler {
            RouteHandler::Auto { thunk, is_async: true } => {
                let ctx_id = insert_http_ctx(Arc::clone(&req), Arc::clone(&resp));
                let task_id = thunk(ctx_id);
                if let Some(sse) = resp.take_pending_sse() {
                    if task_id > 0 {
                        let resp_bg = Arc::clone(&resp);
                        tokio::spawn(async move {
                            await_krnln_task_and_write_resp(task_id, &resp_bg).await;
                            remove_http_ctx(ctx_id);
                            resp_bg.end_sse();
                        });
                    } else {
                        remove_http_ctx(ctx_id);
                        resp.end_sse();
                    }
                    Some(sse)
                } else if task_id <= 0 {
                    remove_http_ctx(ctx_id);
                    None
                } else if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
                    if unsafe { (avt.is_done)(task_id) != 0 } {
                        unsafe {
                            consume_completed_krnln_task(avt, task_id, &resp);
                            (avt.release_task)(task_id);
                        }
                        remove_http_ctx(ctx_id);
                        resp.take_pending_sse()
                    } else {
                        // Suspended async handler: support live mid-flight SSE upgrade via select!
                        let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                        resp.attach_sse_notifier(sse_init_tx);
                        let resp_exec = Arc::clone(&resp);
                        let handler_join = tokio::spawn(async move {
                            await_krnln_task_and_write_resp(task_id, &resp_exec).await;
                            remove_http_ctx(ctx_id);
                            resp_exec.end_sse();
                        });
                        tokio::pin!(handler_join);
                        tokio::pin!(sse_init_rx);
                        tokio::select! {
                            biased;
                            res = &mut sse_init_rx => res.ok(),
                            _ = &mut handler_join => None,
                        }
                    }
                } else {
                    remove_http_ctx(ctx_id);
                    None
                }
            }
            RouteHandler::Auto { thunk, is_async: false } => {
                // Single spawn_blocking (eliminates redundant outer tokio::spawn!)
                let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                resp.attach_sse_notifier(sse_init_tx);
                let ctx_id = insert_http_ctx(Arc::clone(&req), Arc::clone(&resp));
                let resp_exec = Arc::clone(&resp);
                let blocking_join = tokio::task::spawn_blocking(move || {
                    let _ = thunk(ctx_id);
                    remove_http_ctx(ctx_id);
                    resp_exec.end_sse();
                });
                tokio::pin!(blocking_join);
                tokio::pin!(sse_init_rx);
                tokio::select! {
                    biased;
                    res = &mut sse_init_rx => res.ok(),
                    _ = &mut blocking_join => None,
                }
            }
            RouteHandler::Manual(func) => {
                let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
                resp.attach_sse_notifier(sse_init_tx);
                let rc = Arc::clone(&req);
                let rsc = Arc::clone(&resp);
                let blocking_join = tokio::task::spawn_blocking(move || {
                    let req_ptr = Arc::as_ptr(&rc) as isize;
                    let resp_ptr = Arc::as_ptr(&rsc) as isize;
                    func(req_ptr, resp_ptr);
                    rsc.end_sse();
                });
                tokio::pin!(blocking_join);
                tokio::pin!(sse_init_rx);
                tokio::select! {
                    biased;
                    res = &mut sse_init_rx => res.ok(),
                    _ = &mut blocking_join => None,
                }
            }
        }
    } else {
        // Middleware chain + route handler path
        let (sse_init_tx, sse_init_rx) = oneshot::channel::<SseStreamInit>();
        resp.attach_sse_notifier(sse_init_tx);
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
                match route_handler {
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

        tokio::pin!(handler_join);
        tokio::pin!(sse_init_rx);
        tokio::select! {
            biased;
            res = &mut sse_init_rx => res.ok(),
            _ = &mut handler_join => None,
        }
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
        let if_none_match = req.header_str("if-none-match").unwrap_or("");
        let range_hdr = req.header_str("range").unwrap_or("");
        return build_file_http_response(
            Path::new(&spec.path),
            &spec.download_name,
            if_none_match,
            range_hdr,
            is_head,
            &cors_cfg,
            &req_origin,
            hdrs,
        );
    }

    apply_cors_headers(&mut hdrs, &cors_cfg, &req_origin);

    // Optional Gzip compression (skip RwLock when disabled)
    if server.gzip_enabled.load(Ordering::Acquire) {
        let gzip_cfg = server.gzip.read().unwrap_or_else(|e| e.into_inner()).clone();
        let accept_encoding = req.header_str("accept-encoding").unwrap_or("");
        if gzip_cfg.enabled
            && body.len() >= gzip_cfg.min_bytes
            && accept_encoding.to_ascii_lowercase().contains("gzip")
            && !hdrs
                .iter()
                .any(|(k, _)| k.eq_ignore_ascii_case("content-encoding"))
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
                            hdrs.push((Cow::Borrowed("Content-Encoding"), Cow::Borrowed("gzip")));
                            hdrs.push((Cow::Borrowed("Vary"), Cow::Borrowed("Accept-Encoding")));
                        }
                    }
                }
            }
        }
    }

    if is_head {
        hdrs.push((
            Cow::Borrowed("Content-Length"),
            Cow::Owned(body.len().to_string()),
        ));
        return build_hyper_response(status, hdrs, Full::new(Bytes::new()).boxed());
    }

    build_hyper_response(status, hdrs, Full::new(Bytes::from(body)).boxed())
}

fn append_session_cookie_if_needed(
    req: &HttpRequestInner,
    hdrs: &mut Vec<(Cow<'static, str>, Cow<'static, str>)>,
) {
    if req.session_store.is_none() {
        return;
    }
    if req.session_destroyed.load(Ordering::Acquire) {
        hdrs.push((
            Cow::Borrowed("Set-Cookie"),
            Cow::Owned(format!(
                "{}=; Path=/; Max-Age=0; HttpOnly",
                req.session_cookie_name
            )),
        ));
    } else if req.session_created.load(Ordering::Acquire) {
        let sid = req.session_id.read().unwrap_or_else(|e| e.into_inner()).clone();
        if !sid.is_empty() {
            hdrs.push((
                Cow::Borrowed("Set-Cookie"),
                Cow::Owned(format!(
                    "{}={}; Path=/; Max-Age={}; HttpOnly; SameSite=Lax",
                    req.session_cookie_name, sid, req.session_ttl_secs
                )),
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
            if let Ok(canon_file) = std::fs::canonicalize(&candidate) {
                if canon_file.starts_with(&m.canon_root) {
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
    mut extra_hdrs: Vec<(Cow<'static, str>, Cow<'static, str>)>,
) -> Response<RespBody> {
    let Ok(meta) = std::fs::metadata(file_path) else {
        let mut hdrs = vec![(
            Cow::Borrowed("Content-Type"),
            Cow::Borrowed("text/plain; charset=utf-8"),
        )];
        apply_cors_headers(&mut hdrs, cors_cfg, req_origin);
        return build_hyper_response(
            404,
            hdrs,
            Full::new(Bytes::from_static(b"404 Not Found")).boxed(),
        );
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
    let ct: Cow<'static, str> = if mime == "text/html" {
        Cow::Borrowed("text/html; charset=utf-8")
    } else if mime == "text/plain" {
        Cow::Borrowed("text/plain; charset=utf-8")
    } else if mime == "application/json" {
        Cow::Borrowed("application/json; charset=utf-8")
    } else if mime.starts_with("text/") || mime == "application/javascript" {
        Cow::Owned(format!("{mime}; charset=utf-8"))
    } else {
        Cow::Owned(mime)
    };

    if !extra_hdrs
        .iter()
        .any(|(k, _)| k.eq_ignore_ascii_case("content-type"))
    {
        extra_hdrs.push((Cow::Borrowed("Content-Type"), ct));
    }
    extra_hdrs.push((Cow::Borrowed("ETag"), Cow::Owned(etag.clone())));
    extra_hdrs.push((Cow::Borrowed("Accept-Ranges"), Cow::Borrowed("bytes")));
    if !download_name.is_empty() {
        let safe_name = download_name.replace(['"', '\r', '\n'], "_");
        extra_hdrs.push((
            Cow::Borrowed("Content-Disposition"),
            Cow::Owned(format!("attachment; filename=\"{safe_name}\"")),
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
            Cow::Borrowed("Content-Range"),
            Cow::Owned(format!("bytes {start}-{end}/{total_len}")),
        ));
        extra_hdrs.push((
            Cow::Borrowed("Content-Length"),
            Cow::Owned(slice_len.to_string()),
        ));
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

    extra_hdrs.push((
        Cow::Borrowed("Content-Length"),
        Cow::Owned(total_len.to_string()),
    ));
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

unsafe fn consume_completed_krnln_task(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    resp: &HttpResponseInner,
) {
    let mut handled_err = false;
    if (avt.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
        let mut err = edk::abi::ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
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
            resp.set_status(status);
            resp.write_json(&body);
            handled_err = true;
        }
    }
    if !handled_err {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
            resp.write_return_mdata_if_unwritten(&val);
            let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
            if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                edk::host::free(val.value.text_ptr as *mut c_void);
            } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                edk::host::free(val.value.bin_ptr as *mut c_void);
            } else if base == edk::abi::JSON_DATA_TYPE && !val.value.compound_data.is_null() {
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

/// Zero-OS-thread-blocking bridge from `ert` async route task -> Tokio `oneshot`.
async fn await_krnln_task_and_write_resp(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    if unsafe { (avt.is_done)(task_id) != 0 } {
        unsafe {
            consume_completed_krnln_task(avt, task_id, resp);
            (avt.release_task)(task_id);
        }
        return;
    }

    let (tx, rx) = oneshot::channel::<()>();
    let raw = Box::into_raw(Box::new(tx)) as *mut c_void;

    unsafe extern "C" fn on_task_done(_tid: i64, user: *mut c_void) {
        if !user.is_null() {
            let tx = Box::from_raw(user as *mut oneshot::Sender<()>);
            let _ = tx.send(());
        }
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_task_done, raw) };
    if already_done != 0 {
        unsafe { drop(Box::from_raw(raw as *mut oneshot::Sender<()>)) };
    } else {
        let _ = rx.await;
    }
    unsafe {
        consume_completed_krnln_task(avt, task_id, resp);
        (avt.release_task)(task_id);
    }
}

unsafe fn consume_completed_krnln_middleware(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    resp: &HttpResponseInner,
) {
    let mut handled_err = false;
    if (avt.struct_size as usize) >= core::mem::size_of::<edk::abi::AsyncVTable>() {
        let mut err = edk::abi::ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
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
            resp.set_status(status);
            resp.write_json(&body);
            resp.mark_aborted();
            handled_err = true;
        }
    }
    if !handled_err {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 && val.dt_data_type != SDT_NULL {
            let base = val.dt_data_type & !(edk::abi::DT_IS_VAR | edk::abi::DT_IS_ARY);
            if base == SDT_BOOL && val.value.bool_val == 0 {
                resp.mark_aborted();
            } else if base == edk::abi::SDT_TEXT && !val.value.text_ptr.is_null() {
                edk::host::free(val.value.text_ptr as *mut c_void);
            } else if base == edk::abi::SDT_BIN && !val.value.bin_ptr.is_null() {
                edk::host::free(val.value.bin_ptr as *mut c_void);
            }
        }
    }
}

/// Zero-OS-thread-blocking bridge for `@异步 = 真` `@中间件` handlers.
/// If the async middleware resolves to `SDT_BOOL == false`, marks `resp` aborted.
async fn await_krnln_middleware_task(task_id: i64, resp: &Arc<HttpResponseInner>) {
    let avt = unsafe { edk::host::async_vtable().as_ref() };
    let Some(avt) = avt else {
        return;
    };

    if unsafe { (avt.is_done)(task_id) != 0 } {
        unsafe {
            consume_completed_krnln_middleware(avt, task_id, resp);
            (avt.release_task)(task_id);
        }
        return;
    }

    let (tx, rx) = oneshot::channel::<()>();
    let raw = Box::into_raw(Box::new(tx)) as *mut c_void;

    unsafe extern "C" fn on_mw_done(_tid: i64, user: *mut c_void) {
        if !user.is_null() {
            let tx = Box::from_raw(user as *mut oneshot::Sender<()>);
            let _ = tx.send(());
        }
    }

    let already_done = unsafe { (avt.on_complete)(task_id, on_mw_done, raw) };
    if already_done != 0 {
        unsafe { drop(Box::from_raw(raw as *mut oneshot::Sender<()>)) };
    } else {
        let _ = rx.await;
    }
    unsafe {
        consume_completed_krnln_middleware(avt, task_id, resp);
        (avt.release_task)(task_id);
    }
}
