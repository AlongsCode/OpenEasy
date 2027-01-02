//! 基于 hyper/tokio-rustls 的 HTTP/1.1 + HTTP/2 服务器配置与生命周期管理（`HTTP服务器`）。

mod pipeline;
mod static_and_tasks;

pub use self::static_and_tasks::generate_self_signed_cert;

use core::convert::Infallible;
use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU16, AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, Instant};

use bytes::Bytes;
use dashmap::DashMap;
use http::Method;
use http_body_util::combinators::BoxBody;
use tokio::net::TcpListener;
use tokio::sync::{watch, Notify};
use tokio_rustls::TlsAcceptor;

use self::pipeline::serve_connection;
use self::static_and_tasks::load_tls_acceptor;
use crate::openapi::{generate_openapi_spec, OpenApiDocsConfig};
use crate::redis_store::{check_distributed_rate_limit, run_async_blocking, RedisClient};
use crate::runtime::{
    ensure_rustls_provider, snapshot_auto_middlewares, snapshot_auto_routes, tokio_rt,
    PfnAutoRouteThunk, PfnManualRouteHandler, RedisSessionBackend, SessionStore,
};

pub(super) type RespBody = BoxBody<Bytes, Infallible>;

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
pub(super) fn normalize_exact_path(path: &str) -> &str {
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

