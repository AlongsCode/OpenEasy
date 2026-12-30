//! `Redis客户端` 核心实现：连接池管理、String/Hash/List/Set/ZSet、分布式锁、Pub/Sub 自动订阅、
//! 结构体直存与通用 JSON / Pipeline 执行。

use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, RwLock};

use edk::reflect::StructArgRef;

use crate::conn::RedisPool;
use crate::pubsub::{start_auto_subscribe, AutoSubHandle};
use crate::resp::{parse_json_command, parse_json_pipeline, RedisError, RespValue};
use crate::runtime::{block_on, complete_async_text, ensure_rustls_provider, tokio_rt};
use crate::struct_codec::{
    json_string_to_struct_arg, resolve_struct_key, struct_arg_to_json_string,
};
use crate::url::parse_redis_url;

pub const LUA_RENEW_LOCK: &str =
    "if redis.call('GET', KEYS[1]) == ARGV[1] then return redis.call('PEXPIRE', KEYS[1], ARGV[2]) else return 0 end";
pub const LUA_RELEASE_LOCK: &str =
    "if redis.call('GET', KEYS[1]) == ARGV[1] then return redis.call('DEL', KEYS[1]) else return 0 end";

pub struct RedisClientInner {
    pool: RwLock<Option<Arc<RedisPool>>>,
    auto_sub: Mutex<Option<Arc<AutoSubHandle>>>,
    last_error: Mutex<String>,
    has_error: AtomicBool,
}

impl Default for RedisClientInner {
    fn default() -> Self {
        Self::new()
    }
}

impl Drop for RedisClientInner {
    fn drop(&mut self) {
        self.stop_auto_subscribe();
        if let Ok(mut w) = self.pool.write() {
            if let Some(p) = w.take() {
                p.close();
            }
        }
    }
}

impl RedisClientInner {
    pub fn new() -> Self {
        let _ = tokio_rt();
        ensure_rustls_provider();
        Self {
            pool: RwLock::new(None),
            auto_sub: Mutex::new(None),
            last_error: Mutex::new(String::new()),
            has_error: AtomicBool::new(false),
        }
    }

    fn set_error(&self, msg: impl Into<String>) {
        let msg = msg.into();
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        let non_empty = !msg.is_empty();
        *g = msg;
        self.has_error.store(non_empty, Ordering::Release);
    }

    #[inline]
    fn clear_error(&self) {
        if !self.has_error.load(Ordering::Acquire) {
            return;
        }
        let mut g = self.last_error.lock().unwrap_or_else(|e| e.into_inner());
        g.clear();
        self.has_error.store(false, Ordering::Release);
    }

    pub fn last_error(&self) -> String {
        if !self.has_error.load(Ordering::Acquire) {
            return String::new();
        }
        self.last_error
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    fn get_pool(&self) -> Result<Arc<RedisPool>, RedisError> {
        let guard = self.pool.read().unwrap_or_else(|e| e.into_inner());
        match guard.as_ref() {
            Some(p) if !p.is_closed() => Ok(Arc::clone(p)),
            _ => Err(RedisError::io("Redis 客户端未连接")),
        }
    }

    async fn exec_async_inner(&self, args: &[&[u8]]) -> Result<RespValue, RedisError> {
        let pool = self.get_pool()?;
        let res = pool.execute(args).await;
        match &res {
            Ok(_) => self.clear_error(),
            Err(e) => self.set_error(&e.message),
        }
        res
    }

    fn exec_sync(&self, args: &[&[u8]]) -> Result<RespValue, RedisError> {
        block_on(self.exec_async_inner(args))
    }

    // ========================================================================
    // 1. 连接与管理
    // ========================================================================

    async fn connect_inner(
        &self,
        url: &str,
        pool_size: Option<i32>,
        timeout_ms: Option<i32>,
    ) -> Result<bool, RedisError> {
        let cfg = parse_redis_url(url, pool_size, timeout_ms).map_err(RedisError::invalid)?;
        let new_pool = Arc::new(RedisPool::connect(cfg).await?);
        self.stop_auto_subscribe();
        {
            let mut w = self.pool.write().unwrap_or_else(|e| e.into_inner());
            if let Some(old) = w.replace(new_pool) {
                old.close();
            }
        }
        self.clear_error();
        Ok(true)
    }

    pub fn connect_sync(
        &self,
        url: &str,
        pool_size: Option<i32>,
        timeout_ms: Option<i32>,
    ) -> bool {
        match block_on(self.connect_inner(url, pool_size, timeout_ms)) {
            Ok(ok) => ok,
            Err(e) => {
                self.set_error(e.message);
                false
            }
        }
    }

    pub fn connect_async(
        self: Arc<Self>,
        url: String,
        pool_size: Option<i32>,
        timeout_ms: Option<i32>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "Redis客户端.异步连接",
            async move {
                self.connect_inner(&url, pool_size, timeout_ms)
                    .await
                    .map_err(|e| {
                        self.set_error(&e.message);
                        (e.code, e.message)
                    })
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    pub fn close(&self) {
        self.stop_auto_subscribe();
        let mut w = self.pool.write().unwrap_or_else(|e| e.into_inner());
        if let Some(p) = w.take() {
            p.close();
        }
    }

    pub fn is_connected(&self) -> bool {
        let g = self.pool.read().unwrap_or_else(|e| e.into_inner());
        g.as_ref().map(|p| !p.is_closed()).unwrap_or(false)
    }

    pub fn ping(&self) -> bool {
        match self.exec_sync(&[b"PING"]) {
            Ok(RespValue::SimpleString(s)) => s.eq_ignore_ascii_case("PONG"),
            Ok(RespValue::BulkString(b)) => b.eq_ignore_ascii_case(b"PONG"),
            Ok(_) => true,
            Err(_) => false,
        }
    }

    pub fn select_db(&self, db: i32) -> bool {
        let pool = match self.get_pool() {
            Ok(p) => p,
            Err(e) => {
                self.set_error(e.message);
                return false;
            }
        };
        match block_on(pool.select_db(db)) {
            Ok(()) => {
                self.clear_error();
                true
            }
            Err(e) => {
                self.set_error(e.message);
                false
            }
        }
    }

    // ========================================================================
    // 2. String 操作
    // ========================================================================

    async fn set_bytes_inner(
        &self,
        key: &str,
        val: &[u8],
        expire_sec: Option<i64>,
        nx: bool,
    ) -> Result<bool, RedisError> {
        let ex_str;
        let mut args: Vec<&[u8]> = Vec::with_capacity(6);
        args.push(b"SET");
        args.push(key.as_bytes());
        args.push(val);
        if nx {
            args.push(b"NX");
        }
        if let Some(sec) = expire_sec {
            if sec > 0 {
                ex_str = sec.to_string();
                args.push(b"EX");
                args.push(ex_str.as_bytes());
            }
        }
        let resp = self.exec_async_inner(&args).await?;
        Ok(resp.is_ok())
    }

    pub fn set_text(&self, key: &str, val: &str, expire_sec: Option<i64>) -> bool {
        block_on(self.set_bytes_inner(key, val.as_bytes(), expire_sec, false)).unwrap_or(false)
    }

    pub fn set_text_async(
        self: Arc<Self>,
        key: String,
        val: String,
        expire_sec: Option<i64>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "Redis客户端.异步置文本",
            async move {
                self.set_bytes_inner(&key, val.as_bytes(), expire_sec, false)
                    .await
                    .map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    pub fn get_text(&self, key: &str, default: &str) -> String {
        match self.exec_sync(&[b"GET", key.as_bytes()]) {
            Ok(v) => v.as_string_lossy().unwrap_or_else(|| default.to_string()),
            Err(_) => default.to_string(),
        }
    }

    pub fn get_text_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "Redis客户端.异步取文本",
            async move {
                let v = self
                    .exec_async_inner(&[b"GET", key.as_bytes()])
                    .await
                    .map_err(|e| (e.code, e.message))?;
                Ok(v.as_string_lossy().unwrap_or_default())
            },
            complete_async_text,
        )
    }

    pub fn set_bin(&self, key: &str, data: &[u8], expire_sec: Option<i64>) -> bool {
        block_on(self.set_bytes_inner(key, data, expire_sec, false)).unwrap_or(false)
    }

    pub fn get_bin(&self, key: &str) -> Vec<u8> {
        match self.exec_sync(&[b"GET", key.as_bytes()]) {
            Ok(v) => v.into_bytes().unwrap_or_default(),
            Err(_) => Vec::new(),
        }
    }

    pub fn set_text_nx(&self, key: &str, val: &str, expire_sec: Option<i64>) -> bool {
        block_on(self.set_bytes_inner(key, val.as_bytes(), expire_sec, true)).unwrap_or(false)
    }

    pub fn incr_by(&self, key: &str, step: i64) -> i64 {
        let step_s = step.to_string();
        match self.exec_sync(&[b"INCRBY", key.as_bytes(), step_s.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn decr_by(&self, key: &str, step: i64) -> i64 {
        let step_s = step.to_string();
        match self.exec_sync(&[b"DECRBY", key.as_bytes(), step_s.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn del(&self, key: &str) -> i32 {
        match self.exec_sync(&[b"DEL", key.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    pub fn exists(&self, key: &str) -> bool {
        match self.exec_sync(&[b"EXISTS", key.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) > 0,
            Err(_) => false,
        }
    }

    pub fn expire(&self, key: &str, sec: i64) -> bool {
        let sec_s = sec.to_string();
        match self.exec_sync(&[b"EXPIRE", key.as_bytes(), sec_s.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) > 0,
            Err(_) => false,
        }
    }

    pub fn ttl(&self, key: &str) -> i64 {
        match self.exec_sync(&[b"TTL", key.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(-2),
            Err(_) => -2,
        }
    }

    // ========================================================================
    // 3. Hash / List / Set / ZSet 操作
    // ========================================================================

    pub fn hset(&self, key: &str, field: &str, val: &str) -> bool {
        self.exec_sync(&[b"HSET", key.as_bytes(), field.as_bytes(), val.as_bytes()])
            .is_ok()
    }

    pub fn hget(&self, key: &str, field: &str, default: &str) -> String {
        match self.exec_sync(&[b"HGET", key.as_bytes(), field.as_bytes()]) {
            Ok(v) => v.as_string_lossy().unwrap_or_else(|| default.to_string()),
            Err(_) => default.to_string(),
        }
    }

    pub fn hdel(&self, key: &str, field: &str) -> i32 {
        match self.exec_sync(&[b"HDEL", key.as_bytes(), field.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    pub fn hgetall_json(&self, key: &str) -> String {
        match self.exec_sync(&[b"HGETALL", key.as_bytes()]) {
            Ok(v) => v.to_hash_json_string(),
            Err(_) => "{}".to_string(),
        }
    }

    pub fn lpush(&self, key: &str, val: &str) -> i64 {
        match self.exec_sync(&[b"LPUSH", key.as_bytes(), val.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn rpush(&self, key: &str, val: &str) -> i64 {
        match self.exec_sync(&[b"RPUSH", key.as_bytes(), val.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn lpop(&self, key: &str) -> String {
        match self.exec_sync(&[b"LPOP", key.as_bytes()]) {
            Ok(v) => v.as_string_lossy().unwrap_or_default(),
            Err(_) => String::new(),
        }
    }

    pub fn rpop(&self, key: &str) -> String {
        match self.exec_sync(&[b"RPOP", key.as_bytes()]) {
            Ok(v) => v.as_string_lossy().unwrap_or_default(),
            Err(_) => String::new(),
        }
    }

    pub fn lrange_json(&self, key: &str, start: i64, stop: i64) -> String {
        let s1 = start.to_string();
        let s2 = stop.to_string();
        match self.exec_sync(&[b"LRANGE", key.as_bytes(), s1.as_bytes(), s2.as_bytes()]) {
            Ok(v) => v.to_string_array_json(),
            Err(_) => "[]".to_string(),
        }
    }

    pub fn llen(&self, key: &str) -> i64 {
        match self.exec_sync(&[b"LLEN", key.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn sadd(&self, key: &str, member: &str) -> i32 {
        match self.exec_sync(&[b"SADD", key.as_bytes(), member.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    pub fn srem(&self, key: &str, member: &str) -> i32 {
        match self.exec_sync(&[b"SREM", key.as_bytes(), member.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    pub fn sismember(&self, key: &str, member: &str) -> bool {
        match self.exec_sync(&[b"SISMEMBER", key.as_bytes(), member.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) > 0,
            Err(_) => false,
        }
    }

    pub fn smembers_json(&self, key: &str) -> String {
        match self.exec_sync(&[b"SMEMBERS", key.as_bytes()]) {
            Ok(v) => v.to_string_array_json(),
            Err(_) => "[]".to_string(),
        }
    }

    pub fn zadd(&self, key: &str, score: f64, member: &str) -> i32 {
        let score_s = score.to_string();
        match self.exec_sync(&[
            b"ZADD",
            key.as_bytes(),
            score_s.as_bytes(),
            member.as_bytes(),
        ]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    pub fn zscore(&self, key: &str, member: &str) -> f64 {
        match self.exec_sync(&[b"ZSCORE", key.as_bytes(), member.as_bytes()]) {
            Ok(v) => v.as_f64().unwrap_or(0.0),
            Err(_) => 0.0,
        }
    }

    pub fn zrange_json(&self, key: &str, start: i64, stop: i64, desc: bool) -> String {
        let cmd: &[u8] = if desc { b"ZREVRANGE" } else { b"ZRANGE" };
        let s1 = start.to_string();
        let s2 = stop.to_string();
        match self.exec_sync(&[cmd, key.as_bytes(), s1.as_bytes(), s2.as_bytes()]) {
            Ok(v) => v.to_string_array_json(),
            Err(_) => "[]".to_string(),
        }
    }

    pub fn zrem(&self, key: &str, member: &str) -> i32 {
        match self.exec_sync(&[b"ZREM", key.as_bytes(), member.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0) as i32,
            Err(_) => 0,
        }
    }

    // ========================================================================
    // 4. 分布式锁（原子 NX PX + Lua 令牌校验续期与释放）
    // ========================================================================

    pub fn acquire_lock(&self, key: &str, token: &str, expire_ms: i64) -> bool {
        let px_s = expire_ms.max(1).to_string();
        match self.exec_sync(&[
            b"SET",
            key.as_bytes(),
            token.as_bytes(),
            b"NX",
            b"PX",
            px_s.as_bytes(),
        ]) {
            Ok(v) => v.is_ok(),
            Err(_) => false,
        }
    }

    pub fn renew_lock(&self, key: &str, token: &str, expire_ms: i64) -> bool {
        let px_s = expire_ms.max(1).to_string();
        match self.exec_sync(&[
            b"EVAL",
            LUA_RENEW_LOCK.as_bytes(),
            b"1",
            key.as_bytes(),
            token.as_bytes(),
            px_s.as_bytes(),
        ]) {
            Ok(v) => v.as_i64().unwrap_or(0) > 0,
            Err(_) => false,
        }
    }

    pub fn release_lock(&self, key: &str, token: &str) -> bool {
        match self.exec_sync(&[
            b"EVAL",
            LUA_RELEASE_LOCK.as_bytes(),
            b"1",
            key.as_bytes(),
            token.as_bytes(),
        ]) {
            Ok(v) => v.as_i64().unwrap_or(0) > 0,
            Err(_) => false,
        }
    }

    // ========================================================================
    // 5. Pub/Sub 与 `@订阅频道` 自动订阅
    // ========================================================================

    pub fn publish(&self, channel: &str, msg: &str) -> i64 {
        match self.exec_sync(&[b"PUBLISH", channel.as_bytes(), msg.as_bytes()]) {
            Ok(v) => v.as_i64().unwrap_or(0),
            Err(_) => 0,
        }
    }

    pub fn publish_async(self: Arc<Self>, channel: String, msg: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "Redis客户端.异步发布",
            async move {
                let v = self
                    .exec_async_inner(&[b"PUBLISH", channel.as_bytes(), msg.as_bytes()])
                    .await
                    .map_err(|e| (e.code, e.message))?;
                Ok(v.as_i64().unwrap_or(0))
            },
            |task, n| task.complete_i64(n),
        )
    }

    pub fn start_auto_subscribe(&self) -> bool {
        let pool = match self.get_pool() {
            Ok(p) => p,
            Err(e) => {
                self.set_error(e.message);
                return false;
            }
        };
        self.stop_auto_subscribe();
        let cfg = (*pool.config_snapshot()).clone();
        match block_on(start_auto_subscribe(cfg)) {
            Ok(handle) => {
                let mut g = self.auto_sub.lock().unwrap_or_else(|e| e.into_inner());
                *g = Some(handle);
                self.clear_error();
                true
            }
            Err(e) => {
                self.set_error(e.message);
                false
            }
        }
    }

    pub fn stop_auto_subscribe(&self) {
        let mut g = self.auto_sub.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(h) = g.take() {
            h.stop();
        }
    }

    pub fn auto_sub_count(&self) -> i32 {
        let g = self.auto_sub.lock().unwrap_or_else(|e| e.into_inner());
        g.as_ref().map(|h| h.count() as i32).unwrap_or(0)
    }

    // ========================================================================
    // 6. 零样板结构体直存（`ArgState::RECEIVE_STRUCT_DESC` + `@Redis前缀`）
    // ========================================================================

    pub unsafe fn set_struct(
        &self,
        raw_key: &str,
        sarg: StructArgRef<'_>,
        expire_sec: Option<i64>,
    ) -> bool {
        let final_key = resolve_struct_key(raw_key, sarg.desc());
        let json_str = match struct_arg_to_json_string(sarg) {
            Ok(s) => s,
            Err(e) => {
                self.set_error(e);
                return false;
            }
        };
        self.set_text(&final_key, &json_str, expire_sec)
    }

    pub unsafe fn get_struct(&self, raw_key: &str, sarg: StructArgRef<'_>) -> bool {
        let final_key = resolve_struct_key(raw_key, sarg.desc());
        let resp = match self.exec_sync(&[b"GET", final_key.as_bytes()]) {
            Ok(v) => v,
            Err(_) => return false,
        };
        let Some(json_str) = resp.as_string_lossy() else {
            self.set_error(format!("Redis 键不存在: {final_key}"));
            return false;
        };
        match json_string_to_struct_arg(&json_str, sarg) {
            Ok(()) => {
                self.clear_error();
                true
            }
            Err(e) => {
                self.set_error(e);
                false
            }
        }
    }

    // ========================================================================
    // 7. 通用命令 JSON 与单 RTT 管道执行
    // ========================================================================

    async fn exec_json_inner(&self, cmd_json: &str) -> Result<String, RedisError> {
        let owned_args = parse_json_command(cmd_json)?;
        let slices: Vec<&[u8]> = owned_args.iter().map(|v| v.as_slice()).collect();
        let resp = self.exec_async_inner(&slices).await?;
        Ok(serde_json::to_string(&resp.to_json()).unwrap_or_else(|_| "null".to_string()))
    }

    pub fn exec_json(&self, cmd_json: &str) -> String {
        match block_on(self.exec_json_inner(cmd_json)) {
            Ok(s) => s,
            Err(e) => {
                self.set_error(e.message);
                String::new()
            }
        }
    }

    pub fn exec_json_async(self: Arc<Self>, cmd_json: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "Redis客户端.异步执行JSON",
            async move {
                self.exec_json_inner(&cmd_json).await.map_err(|e| {
                    self.set_error(&e.message);
                    (e.code, e.message)
                })
            },
            complete_async_text,
        )
    }

    pub fn pipeline_json(&self, commands_json: &str) -> String {
        let commands = match parse_json_pipeline(commands_json) {
            Ok(c) => c,
            Err(e) => {
                self.set_error(e.message);
                return String::new();
            }
        };
        let pool = match self.get_pool() {
            Ok(p) => p,
            Err(e) => {
                self.set_error(e.message);
                return String::new();
            }
        };
        match block_on(pool.execute_pipeline(&commands)) {
            Ok(vals) => {
                self.clear_error();
                let json_arr: Vec<serde_json::Value> = vals.iter().map(RespValue::to_json).collect();
                serde_json::to_string(&json_arr).unwrap_or_else(|_| "[]".to_string())
            }
            Err(e) => {
                self.set_error(e.message);
                String::new()
            }
        }
    }
}
