//! URL/Query/Cookie 解析、路径模板匹配、内置/Redis Session 存储与 `HttpRequestInner` 请求上下文。

use std::borrow::Cow;
use std::collections::HashMap;
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, OnceLock, RwLock};
use std::time::{Duration, Instant};

use dashmap::DashMap;
use edk::abi::{MDataInf, DT_IS_ARY, DT_IS_VAR, SDT_TEXT};
use http::{HeaderMap, Method, Uri};

use super::{read_i32, read_text, slot_from_arg};

// ============================================================================
// 3. URL Decoding, Query/Cookie Parsing, Route Template Matching, JSON Escape
// ============================================================================

pub fn percent_decode(s: &str) -> String {
    let bytes = s.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            b'+' => {
                out.push(b' ');
                i += 1;
            }
            b'%' if i + 2 < bytes.len() => {
                if let (Some(h), Some(l)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                    out.push((h << 4) | l);
                    i += 3;
                } else {
                    out.push(b'%');
                    i += 1;
                }
            }
            b => {
                out.push(b);
                i += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[inline]
fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

pub fn parse_query_string(raw: &str) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for pair in raw.split('&') {
        if pair.is_empty() {
            continue;
        }
        if let Some((k, v)) = pair.split_once('=') {
            map.insert(percent_decode(k), percent_decode(v));
        } else {
            map.insert(percent_decode(pair), String::new());
        }
    }
    map
}

pub fn parse_cookies(header_val: &str) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for part in header_val.split(';') {
        let trimmed = part.trim();
        if let Some((k, v)) = trimmed.split_once('=') {
            map.insert(k.trim().to_string(), v.trim().to_string());
        }
    }
    map
}

pub fn json_escape(s: &str) -> String {
    serde_json::to_string(s).unwrap_or_else(|_| "\"\"".to_string())
}

/// 匹配路径模板（支持 `:name` 路径参数、`{name}` 占位符与 `*` 通配符）。
pub fn match_route_pattern(pattern: &str, path: &str) -> Option<HashMap<String, String>> {
    let pat_segs: Vec<&str> = pattern.split('/').filter(|s| !s.is_empty()).collect();
    let path_segs: Vec<&str> = path.split('/').filter(|s| !s.is_empty()).collect();

    let mut params = HashMap::new();
    let mut pi = 0usize;
    let mut si = 0usize;

    while pi < pat_segs.len() {
        let p = pat_segs[pi];
        if p == "*" || p == "**" || p.starts_with('*') {
            let rest = path_segs[si..].join("/");
            let key = p.trim_start_matches('*');
            params.insert(
                if key.is_empty() { "*".to_string() } else { key.to_string() },
                percent_decode(&rest),
            );
            return Some(params);
        }
        if si >= path_segs.len() {
            return None;
        }
        if let Some(name) = p.strip_prefix(':') {
            params.insert(name.to_string(), percent_decode(path_segs[si]));
        } else if p.starts_with('{') && p.ends_with('}') && p.len() > 2 {
            params.insert(p[1..p.len() - 1].to_string(), percent_decode(path_segs[si]));
        } else if p != path_segs[si] {
            return None;
        }
        pi += 1;
        si += 1;
    }

    if si == path_segs.len() {
        Some(params)
    } else {
        None
    }
}

// ============================================================================
// 4. Built-in Server Session Store (DashMap + TTL)
// ============================================================================

#[derive(Debug, Clone)]
pub struct SessionRecord {
    pub data: HashMap<String, String>,
    pub expires_at: Instant,
}

#[derive(Debug, Clone)]
pub struct RedisSessionBackend {
    pub client: Arc<crate::redis_store::RedisClient>,
    pub key_prefix: String,
    pub default_ttl_secs: u64,
}

#[derive(Debug, Default)]
pub struct SessionStore {
    sessions: DashMap<String, SessionRecord>,
    redis: RwLock<Option<RedisSessionBackend>>,
}

impl SessionStore {
    pub fn new() -> Self {
        Self {
            sessions: DashMap::new(),
            redis: RwLock::new(None),
        }
    }

    pub fn set_redis_backend(&self, backend: Option<RedisSessionBackend>) {
        *self.redis.write().unwrap_or_else(|e| e.into_inner()) = backend;
    }

    fn redis_backend(&self) -> Option<RedisSessionBackend> {
        self.redis.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    fn get_local(&self, sid: &str, key: &str, ttl_secs: u64) -> Option<String> {
        let now = Instant::now();
        if let Some(mut rec) = self.sessions.get_mut(sid) {
            if now >= rec.expires_at {
                drop(rec);
                self.sessions.remove(sid);
                return None;
            }
            let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
            rec.expires_at = now + Duration::from_secs(eff_ttl);
            return rec.data.get(key).cloned();
        }
        None
    }

    fn set_local(&self, sid: &str, key: &str, val: &str, ttl_secs: u64) {
        let now = Instant::now();
        let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
        let exp = now + Duration::from_secs(eff_ttl);
        let mut entry = self.sessions.entry(sid.to_string()).or_insert_with(|| SessionRecord {
            data: HashMap::new(),
            expires_at: exp,
        });
        if now >= entry.expires_at {
            entry.data.clear();
        }
        entry.expires_at = exp;
        entry.data.insert(key.to_string(), val.to_string());
    }

    fn sync_local_map(&self, sid: &str, data: HashMap<String, String>, ttl_secs: u64) {
        let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
        let exp = Instant::now() + Duration::from_secs(eff_ttl);
        self.sessions
            .insert(sid.to_string(), SessionRecord { data, expires_at: exp });
    }

    fn remove_key_local(&self, sid: &str, key: &str) -> bool {
        if let Some(mut rec) = self.sessions.get_mut(sid) {
            rec.data.remove(key).is_some()
        } else {
            false
        }
    }

    fn destroy_local(&self, sid: &str) -> bool {
        self.sessions.remove(sid).is_some()
    }

    pub fn get(&self, sid: &str, key: &str, ttl_secs: u64) -> Option<String> {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = if ttl_secs == 0 {
                rb.default_ttl_secs.max(1)
            } else {
                ttl_secs
            };
            let client = Arc::clone(&rb.client);
            let res = crate::redis_store::run_async_blocking(async move { client.get(&rkey).await });
            match res {
                Ok(Some(json_str)) => {
                    if let Ok(map) = serde_json::from_str::<HashMap<String, String>>(&json_str) {
                        let val = map.get(key).cloned();
                        self.sync_local_map(sid, map, eff_ttl);
                        return val;
                    }
                    return None;
                }
                Ok(None) => return None,
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] GET failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.get_local(sid, key, ttl_secs)
    }

    pub fn set(&self, sid: &str, key: &str, val: &str, ttl_secs: u64) {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = if ttl_secs == 0 {
                rb.default_ttl_secs.max(1)
            } else {
                ttl_secs
            };
            let client = Arc::clone(&rb.client);
            let k = key.to_string();
            let v = val.to_string();
            let res = crate::redis_store::run_async_blocking(async move {
                let mut map = match client.get(&rkey).await? {
                    Some(json_str) => serde_json::from_str::<HashMap<String, String>>(&json_str)
                        .unwrap_or_default(),
                    None => HashMap::new(),
                };
                map.insert(k, v);
                let payload = serde_json::to_string(&map).unwrap_or_else(|_| "{}".to_string());
                client.setex(&rkey, eff_ttl, &payload).await?;
                Ok::<HashMap<String, String>, crate::redis_store::RedisError>(map)
            });
            match res {
                Ok(map) => {
                    self.sync_local_map(sid, map, eff_ttl);
                    return;
                }
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] SETEX failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.set_local(sid, key, val, ttl_secs);
    }

    pub fn remove_key(&self, sid: &str, key: &str) -> bool {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = rb.default_ttl_secs.max(1);
            let client = Arc::clone(&rb.client);
            let k = key.to_string();
            let res = crate::redis_store::run_async_blocking(async move {
                let Some(json_str) = client.get(&rkey).await? else {
                    return Ok::<
                        (bool, Option<HashMap<String, String>>),
                        crate::redis_store::RedisError,
                    >((false, None));
                };
                let mut map = serde_json::from_str::<HashMap<String, String>>(&json_str)
                    .unwrap_or_default();
                let removed = map.remove(&k).is_some();
                if removed {
                    let payload = serde_json::to_string(&map).unwrap_or_else(|_| "{}".to_string());
                    client.setex(&rkey, eff_ttl, &payload).await?;
                }
                Ok((removed, Some(map)))
            });
            match res {
                Ok((removed, maybe_map)) => {
                    if let Some(map) = maybe_map {
                        self.sync_local_map(sid, map, eff_ttl);
                    } else {
                        self.remove_key_local(sid, key);
                    }
                    return removed;
                }
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] remove_key failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.remove_key_local(sid, key)
    }

    pub fn destroy(&self, sid: &str) -> bool {
        let local_removed = self.destroy_local(sid);
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let client = Arc::clone(&rb.client);
            let res =
                crate::redis_store::run_async_blocking(async move { client.del(&rkey).await });
            match res {
                Ok(n) => return n > 0 || local_removed,
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] DEL failed, local DashMap cleared: {err}"
                    );
                }
            }
        }
        local_removed
    }
}

// ============================================================================
// 5. Shared HTTP Request / Response Structures & Auto-Route/Middleware Registry
// ============================================================================

#[derive(Debug, Clone)]
pub struct UploadedFile {
    pub field_name: String,
    pub file_name: String,
    pub content_type: String,
    pub data: Vec<u8>,
}

#[derive(Debug)]
pub struct HttpRequestInner {
    pub method: Method,
    pub uri: Uri,
    pub version: &'static str,
    pub path_params: HashMap<String, String>,
    pub query_params: HashMap<String, String>,
    pub form_params: HashMap<String, String>,
    pub files: Vec<UploadedFile>,
    pub headers: HeaderMap,
    pub cookies_cache: OnceLock<HashMap<String, String>>,
    pub body: Vec<u8>,
    pub peer_addr: Option<SocketAddr>,
    pub attrs: RwLock<HashMap<String, String>>,
    // Session wiring (populated when HttpServer.EnableSession is active)
    pub session_store: Option<Arc<SessionStore>>,
    pub session_cookie_name: Cow<'static, str>,
    pub session_ttl_secs: u64,
    pub session_id: RwLock<String>,
    pub session_created: AtomicBool,
    pub session_destroyed: AtomicBool,
}

impl Default for HttpRequestInner {
    fn default() -> Self {
        Self {
            method: Method::GET,
            uri: Uri::from_static("/"),
            version: "HTTP/1.1",
            path_params: HashMap::new(),
            query_params: HashMap::new(),
            form_params: HashMap::new(),
            files: Vec::new(),
            headers: HeaderMap::new(),
            cookies_cache: OnceLock::new(),
            body: Vec::new(),
            peer_addr: None,
            attrs: RwLock::new(HashMap::new()),
            session_store: None,
            session_cookie_name: Cow::Borrowed("ESESSIONID"),
            session_ttl_secs: 3600,
            session_id: RwLock::new(String::new()),
            session_created: AtomicBool::new(false),
            session_destroyed: AtomicBool::new(false),
        }
    }
}

impl HttpRequestInner {
    #[inline]
    pub fn method_str(&self) -> &str {
        self.method.as_str()
    }

    #[inline]
    pub fn path(&self) -> &str {
        self.uri.path()
    }

    #[inline]
    pub fn raw_query(&self) -> &str {
        self.uri.query().unwrap_or("")
    }

    #[inline]
    pub fn header_str(&self, name: &str) -> Option<&str> {
        self.headers.get(name).and_then(|v| v.to_str().ok())
    }

    pub fn cookies_map(&self) -> &HashMap<String, String> {
        self.cookies_cache.get_or_init(|| {
            let mut merged = HashMap::new();
            for v in self.headers.get_all(http::header::COOKIE) {
                if let Ok(s) = v.to_str() {
                    for (k, val) in parse_cookies(s) {
                        merged.insert(k, val);
                    }
                }
            }
            merged
        })
    }

    #[inline]
    pub fn get_cookie(&self, name: &str) -> Option<String> {
        if !self.headers.contains_key(http::header::COOKIE) {
            return None;
        }
        self.cookies_map().get(name).cloned()
    }

    pub fn remote_addr_string(&self) -> String {
        self.peer_addr.map(|p| p.to_string()).unwrap_or_default()
    }

    pub fn get_param_auto(&self, name: &str) -> Option<String> {
        if let Some(v) = self.path_params.get(name) {
            return Some(v.clone());
        }
        if let Some(v) = self.query_params.get(name) {
            return Some(v.clone());
        }
        if let Some(v) = self.form_params.get(name) {
            return Some(v.clone());
        }
        None
    }

    pub fn get_header(&self, name: &str) -> String {
        let mut iter = self.headers.get_all(name).iter().filter_map(|v| v.to_str().ok());
        let Some(first) = iter.next() else {
            return String::new();
        };
        let mut out = first.to_string();
        for next in iter {
            out.push_str(", ");
            out.push_str(next);
        }
        out
    }

    pub fn client_ip(&self) -> String {
        if let Some(xff) = self.header_str("x-forwarded-for") {
            if let Some(first) = xff.split(',').next().map(|s| s.trim()).filter(|s| !s.is_empty()) {
                return first.to_string();
            }
        }
        if let Some(xri) = self.header_str("x-real-ip") {
            let trimmed = xri.trim();
            if !trimmed.is_empty() {
                return trimmed.to_string();
            }
        }
        self.peer_addr.map(|sa| sa.ip().to_string()).unwrap_or_default()
    }

    pub fn all_params_json(&self) -> String {
        let mut merged = serde_json::Map::new();
        for (k, v) in &self.form_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        for (k, v) in &self.query_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        for (k, v) in &self.path_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        serde_json::Value::Object(merged).to_string()
    }

    pub fn all_headers_json(&self) -> String {
        let mut obj = serde_json::Map::new();
        for (k, v) in &self.headers {
            if let Ok(s) = v.to_str() {
                let key = k.as_str().to_string();
                match obj.get_mut(&key) {
                    Some(serde_json::Value::String(existing)) => {
                        existing.push_str(", ");
                        existing.push_str(s);
                    }
                    _ => {
                        obj.insert(key, serde_json::Value::String(s.to_string()));
                    }
                }
            }
        }
        serde_json::Value::Object(obj).to_string()
    }

    pub fn find_upload_file_by_key_or_index(&self, args: &[MDataInf], idx: usize) -> Option<&UploadedFile> {
        let a = slot_from_arg(args, idx)?;
        let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
        if base == SDT_TEXT {
            let field = read_text(args, idx);
            if let Some(f) = self.files.iter().find(|f| f.field_name == field) {
                return Some(f);
            }
            if let Ok(i) = field.trim().parse::<usize>() {
                if i >= 1 {
                    return self.files.get(i - 1);
                }
            }
            None
        } else {
            let one_based = read_i32(args, idx, 1);
            if one_based >= 1 {
                self.files.get((one_based - 1) as usize)
            } else {
                None
            }
        }
    }

    pub fn ensure_session_id(&self) -> String {
        {
            let cur = self.session_id.read().unwrap_or_else(|e| e.into_inner());
            if !cur.is_empty() {
                return cur.clone();
            }
        }
        let mut cur = self.session_id.write().unwrap_or_else(|e| e.into_inner());
        if cur.is_empty() {
            if let Some(existing) = self.get_cookie(self.session_cookie_name.as_ref()) {
                if !existing.is_empty() {
                    *cur = existing.clone();
                    return existing;
                }
            }
            let fresh = uuid::Uuid::new_v4().simple().to_string();
            *cur = fresh;
            self.session_created.store(true, Ordering::Release);
        }
        cur.clone()
    }

    pub fn get_session(&self, key: &str) -> Option<String> {
        let store = self.session_store.as_ref()?;
        let sid = {
            let cur = self.session_id.read().unwrap_or_else(|e| e.into_inner());
            if !cur.is_empty() {
                cur.clone()
            } else {
                self.get_cookie(self.session_cookie_name.as_ref()).unwrap_or_default()
            }
        };
        if sid.is_empty() {
            return None;
        }
        store.get(&sid, key, self.session_ttl_secs)
    }

    pub fn set_session(&self, key: &str, val: &str) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        self.session_destroyed.store(false, Ordering::Release);
        store.set(&sid, key, val, self.session_ttl_secs);
        true
    }

    pub fn remove_session_key(&self, key: &str) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        store.remove_key(&sid, key)
    }

    pub fn destroy_session(&self) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        self.session_destroyed.store(true, Ordering::Release);
        store.destroy(&sid)
    }
}

