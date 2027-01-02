//! 声明式 `@eRPC方法`、`@eRPC中间件` 与 `@eRPC事件` 注册表及匹配逻辑。

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{OnceLock, RwLock};

pub type PfnAutoRpcThunk = unsafe extern "C" fn(ctx_id: i64) -> i64;

#[derive(Clone)]
pub struct AutoRpcMethodEntry {
    pub method: String,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

#[derive(Clone)]
pub struct AutoRpcMiddlewareEntry {
    pub prefix: String,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

#[derive(Clone)]
pub struct AutoRpcEventEntry {
    /// 0 = 上线(connect), 1 = 断开(disconnect), 2 = 消息(raw message)
    pub event_kind: i32,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

static AUTO_RPC_METHODS: OnceLock<RwLock<Vec<AutoRpcMethodEntry>>> = OnceLock::new();
static AUTO_RPC_MIDDLEWARES: OnceLock<RwLock<Vec<AutoRpcMiddlewareEntry>>> = OnceLock::new();
static HAS_MIDDLEWARES: AtomicBool = AtomicBool::new(false);
static AUTO_RPC_EVENTS: OnceLock<RwLock<Vec<AutoRpcEventEntry>>> = OnceLock::new();

fn methods_table() -> &'static RwLock<Vec<AutoRpcMethodEntry>> {
    AUTO_RPC_METHODS.get_or_init(|| RwLock::new(Vec::new()))
}

fn middlewares_table() -> &'static RwLock<Vec<AutoRpcMiddlewareEntry>> {
    AUTO_RPC_MIDDLEWARES.get_or_init(|| RwLock::new(Vec::new()))
}

fn events_table() -> &'static RwLock<Vec<AutoRpcEventEntry>> {
    AUTO_RPC_EVENTS.get_or_init(|| RwLock::new(Vec::new()))
}

pub(super) fn has_middlewares() -> bool {
    HAS_MIDDLEWARES.load(Ordering::Acquire)
}

pub fn register_rpc_method(method: &str, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = methods_table().write().unwrap_or_else(|e| e.into_inner());
    let name = method.trim().to_string();
    if let Some(pos) = g.iter().position(|e| e.method == name) {
        g[pos] = AutoRpcMethodEntry {
            method: name,
            thunk,
            is_async,
        };
    } else {
        g.push(AutoRpcMethodEntry {
            method: name,
            thunk,
            is_async,
        });
    }
    g.len()
}

pub fn register_rpc_middleware(prefix: &str, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = middlewares_table().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRpcMiddlewareEntry {
        prefix: prefix.trim().to_string(),
        thunk,
        is_async,
    });
    HAS_MIDDLEWARES.store(true, Ordering::Release);
    g.len()
}

pub fn register_rpc_event(event_kind: i32, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = events_table().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRpcEventEntry {
        event_kind,
        thunk,
        is_async,
    });
    g.len()
}

pub fn has_any_declarative_methods() -> bool {
    methods_table()
        .read()
        .map(|g| !g.is_empty())
        .unwrap_or(false)
}

pub fn lookup_rpc_method(method: &str) -> Option<AutoRpcMethodEntry> {
    methods_table()
        .read()
        .ok()
        .and_then(|g| g.iter().find(|e| e.method == method).cloned())
}

pub fn matching_middlewares(method: &str) -> Vec<AutoRpcMiddlewareEntry> {
    if !HAS_MIDDLEWARES.load(Ordering::Acquire) {
        return Vec::new();
    }
    middlewares_table()
        .read()
        .map(|g| {
            g.iter()
                .filter(|m| rpc_middleware_matches(&m.prefix, method))
                .cloned()
                .collect()
        })
        .unwrap_or_default()
}

pub fn matching_events(event_kind: i32) -> Vec<AutoRpcEventEntry> {
    events_table()
        .read()
        .map(|g| {
            g.iter()
                .filter(|e| e.event_kind == event_kind)
                .cloned()
                .collect()
        })
        .unwrap_or_default()
}

pub fn rpc_middleware_matches(prefix: &str, method: &str) -> bool {
    let p = prefix.trim();
    if p.is_empty() || p == "*" || p == "真" || p.eq_ignore_ascii_case("true") {
        return true;
    }
    if method == p {
        return true;
    }
    if let Some(rest) = method.strip_prefix(p) {
        if p.ends_with('.') || p.ends_with('/') {
            return true;
        }
        return rest.starts_with('.') || rest.starts_with('/');
    }
    false
}

#[cfg(test)]
pub fn clear_declarative_registries() {
    HAS_MIDDLEWARES.store(false, Ordering::Release);
    if let Ok(mut g) = methods_table().write() {
        g.clear();
    }
    if let Ok(mut g) = middlewares_table().write() {
        g.clear();
    }
    if let Ok(mut g) = events_table().write() {
        g.clear();
    }
}
