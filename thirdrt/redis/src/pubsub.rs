//! `@订阅频道` 全局启动期钩子路由表、通用 `AttrHookRegRef::invoke` 回调调度与独立异步自动订阅引擎。

use core::ffi::{c_char, c_void};
use std::collections::BTreeSet;
use std::ffi::CString;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Duration;

use dashmap::DashMap;
use edk::abi::{AttrHookRegistration, MDataInf, SDT_INT64, SDT_TEXT};
use edk::reflect::AttrHookRegRef;
use tokio::sync::watch;

use crate::conn::RedisConn;
use crate::resp::{glob_match, RedisError, RespValue};
use crate::runtime::tokio_handle;
use crate::url::RedisConfig;

#[derive(Clone, Debug)]
pub struct SubRouteEntry {
    pub pattern: String,
    pub is_pattern: bool,
    pub target_id: u32,
    pub owner_name: String,
    pub target_name: String,
    /// 指向编译器静态常量区 `AttrHookRegistration` 的裸地址（进程生命周期有效）。
    pub reg_ptr: usize,
    pub is_async: bool,
    pub is_fallible: bool,
    pub param_count: usize,
}

static EXACT_ROUTES: OnceLock<DashMap<String, Vec<SubRouteEntry>>> = OnceLock::new();
static PATTERN_ROUTES: OnceLock<DashMap<String, Vec<SubRouteEntry>>> = OnceLock::new();
static ACTIVE_CONTROLLERS: OnceLock<Mutex<Vec<Arc<AutoSubHandle>>>> = OnceLock::new();

fn exact_routes() -> &'static DashMap<String, Vec<SubRouteEntry>> {
    EXACT_ROUTES.get_or_init(DashMap::new)
}

fn pattern_routes() -> &'static DashMap<String, Vec<SubRouteEntry>> {
    PATTERN_ROUTES.get_or_init(DashMap::new)
}

fn active_controllers() -> &'static Mutex<Vec<Arc<AutoSubHandle>>> {
    ACTIVE_CONTROLLERS.get_or_init(|| Mutex::new(Vec::new()))
}

#[inline]
pub fn is_glob_pattern(s: &str) -> bool {
    s.contains('*') || s.contains('?') || s.contains('[')
}

/// 供隐藏槽位 `_Redis钩子注册` 调用：解析 `AttrHookRegistration*` 并登记到全局订阅路由表。
pub fn register_hook_from_arg(arg: &MDataInf) -> i32 {
    let Some(reg) = (unsafe { AttrHookRegRef::from_arg(arg) }) else {
        return registered_route_count() as i32;
    };
    register_hook_ref(reg) as i32
}

pub fn register_hook_ref(reg: AttrHookRegRef<'_>) -> usize {
    if reg.invoke_thunk().is_none() {
        return registered_route_count();
    }
    let pattern = reg.attr_value().trim().to_string();
    if pattern.is_empty() {
        return registered_route_count();
    }
    let is_pattern = is_glob_pattern(&pattern);
    let entry = SubRouteEntry {
        is_pattern,
        pattern: pattern.clone(),
        target_id: reg.target_id(),
        owner_name: reg.owner_name().to_string(),
        target_name: reg.target_name().to_string(),
        reg_ptr: (reg.as_raw() as *const AttrHookRegistration) as usize,
        is_async: reg.is_async(),
        is_fallible: reg.is_fallible(),
        param_count: reg.params().len(),
    };

    let map = if is_pattern {
        pattern_routes()
    } else {
        exact_routes()
    };
    let mut bucket = map.entry(pattern).or_default();
    if !bucket
        .iter()
        .any(|e| e.target_id == entry.target_id && e.reg_ptr == entry.reg_ptr)
    {
        bucket.push(entry);
    }
    drop(bucket);
    registered_route_count()
}

pub fn registered_route_count() -> usize {
    let a: usize = exact_routes().iter().map(|e| e.value().len()).sum();
    let b: usize = pattern_routes().iter().map(|e| e.value().len()).sum();
    a + b
}

pub fn snapshot_routes() -> Vec<SubRouteEntry> {
    let mut out = Vec::new();
    for e in exact_routes().iter() {
        out.extend(e.value().iter().cloned());
    }
    for e in pattern_routes().iter() {
        out.extend(e.value().iter().cloned());
    }
    out
}

#[cfg(test)]
pub fn clear_routes_for_test() {
    exact_routes().clear();
    pattern_routes().clear();
}

pub fn shutdown_all_auto_subscribers() {
    if let Ok(mut g) = active_controllers().lock() {
        for h in g.drain(..) {
            h.stop();
        }
    }
}

fn sanitize_cstring(s: &str) -> CString {
    if let Ok(cs) = CString::new(s) {
        return cs;
    }
    let clean: String = s.chars().map(|c| if c == '\0' { ' ' } else { c }).collect();
    CString::new(clean).unwrap_or_else(|_| CString::new("").unwrap())
}

struct AsyncKeepAlive {
    _chan: CString,
    _msg: CString,
}

unsafe extern "C" fn on_async_sub_complete(tid: i64, ctx: *mut c_void) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        if !ctx.is_null() {
            drop(Box::from_raw(ctx as *mut AsyncKeepAlive));
        }
        if tid > 0 {
            if let Some(avt) = edk::host::async_vtable().as_ref() {
                (avt.release_task)(tid);
            }
        }
    }));
}

/// 通过 `AttrHookRegRef::invoke` 回调目标易语言子程序（兼容同步与 `@异步`）。
fn invoke_route(route: &SubRouteEntry, channel: &str, payload: &str) {
    if route.reg_ptr == 0 {
        return;
    }
    let Some(reg) = (unsafe { AttrHookRegRef::from_ptr(route.reg_ptr as *const AttrHookRegistration) }) else {
        return;
    };

    let c_chan = sanitize_cstring(channel);
    let c_msg = sanitize_cstring(payload);

    let mut a0 = MDataInf::zeroed();
    a0.dt_data_type = SDT_TEXT;
    a0.value.text_ptr = c_chan.as_ptr() as *mut c_char;

    let mut a1 = MDataInf::zeroed();
    a1.dt_data_type = SDT_TEXT;
    a1.value.text_ptr = c_msg.as_ptr() as *mut c_char;

    let (status, ret, err) = unsafe {
        match route.param_count {
            0 => reg.invoke(&[]),
            1 => reg.invoke(&[a1]),
            _ => reg.invoke(&[a0, a1]),
        }
    };

    // 释放同步 `@可错误` 回传的错误信息堆内存
    let em = err.msg;
    let es = err.source;
    let et = err.trace;
    if !em.is_null() {
        edk::host::free(em as *mut c_void);
    }
    if !es.is_null() {
        edk::host::free(es as *mut c_void);
    }
    if !et.is_null() {
        edk::host::free(et as *mut c_void);
    }

    if route.is_async && status == 0 && ret.dt_data_type == SDT_INT64 {
        let tid = unsafe { ret.value.int64_val };
        if tid > 0 {
            if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
                let keep = Box::into_raw(Box::new(AsyncKeepAlive {
                    _chan: c_chan,
                    _msg: c_msg,
                }));
                let already_done = unsafe { (avt.on_complete)(tid, on_async_sub_complete, keep as *mut c_void) };
                if already_done != 0 {
                    unsafe {
                        drop(Box::from_raw(keep));
                        (avt.release_task)(tid);
                    }
                }
            }
        }
    }
}

pub fn dispatch_message(channel: &str, payload: &str, matched_pattern: Option<&str>) {
    let matched: Vec<SubRouteEntry> = match matched_pattern {
        None => exact_routes()
            .get(channel)
            .map(|v| v.value().clone())
            .unwrap_or_default(),
        Some(pat) => {
            let mut list = Vec::new();
            if let Some(exact_pat) = pattern_routes().get(pat) {
                list.extend(exact_pat.value().iter().cloned());
            } else {
                for entry in pattern_routes().iter() {
                    if glob_match(entry.key(), channel) {
                        list.extend(entry.value().iter().cloned());
                    }
                }
            }
            list
        }
    };

    if matched.is_empty() {
        return;
    }

    let ch = channel.to_string();
    let msg = payload.to_string();
    let handle = tokio_handle();
    for route in matched {
        let ch_i = ch.clone();
        let msg_i = msg.clone();
        handle.spawn_blocking(move || {
            let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                invoke_route(&route, &ch_i, &msg_i);
            }));
        });
    }
}

pub struct AutoSubHandle {
    stop_tx: watch::Sender<bool>,
    running: AtomicBool,
    sub_count: AtomicUsize,
}

impl AutoSubHandle {
    pub fn stop(&self) {
        self.running.store(false, Ordering::Release);
        self.sub_count.store(0, Ordering::Release);
        let _ = self.stop_tx.send(true);
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn count(&self) -> usize {
        if self.is_running() {
            self.sub_count.load(Ordering::Acquire)
        } else {
            0
        }
    }
}

fn handle_pubsub_frame(frame: RespValue) {
    let items = match frame {
        RespValue::Array(v) | RespValue::Push(v) => v,
        _ => return,
    };
    if items.is_empty() {
        return;
    }
    let kind = items[0].as_string_lossy().unwrap_or_default();
    if kind.eq_ignore_ascii_case("message") && items.len() >= 3 {
        let ch = items[1].as_string_lossy().unwrap_or_default();
        let payload = items[2].as_string_lossy().unwrap_or_default();
        dispatch_message(&ch, &payload, None);
    } else if kind.eq_ignore_ascii_case("pmessage") && items.len() >= 4 {
        let pat = items[1].as_string_lossy().unwrap_or_default();
        let ch = items[2].as_string_lossy().unwrap_or_default();
        let payload = items[3].as_string_lossy().unwrap_or_default();
        dispatch_message(&ch, &payload, Some(&pat));
    }
}

async fn send_subscriptions(
    conn: &mut RedisConn,
    exact: &[String],
    patterns: &[String],
    dur: Duration,
) -> Result<(), RedisError> {
    if !exact.is_empty() {
        let mut cmd: Vec<&[u8]> = Vec::with_capacity(exact.len() + 1);
        cmd.push(b"SUBSCRIBE");
        for ch in exact {
            cmd.push(ch.as_bytes());
        }
        conn.send_only(&cmd, dur).await?;
        let mut acks = 0usize;
        while acks < exact.len() {
            let v = tokio::time::timeout(dur, conn.read_one())
                .await
                .map_err(|_| RedisError::timeout("等待 SUBSCRIBE 确认超时"))??;
            if is_sub_ack(&v, "subscribe") {
                acks += 1;
            } else {
                handle_pubsub_frame(v);
            }
        }
    }
    if !patterns.is_empty() {
        let mut cmd: Vec<&[u8]> = Vec::with_capacity(patterns.len() + 1);
        cmd.push(b"PSUBSCRIBE");
        for pat in patterns {
            cmd.push(pat.as_bytes());
        }
        conn.send_only(&cmd, dur).await?;
        let mut acks = 0usize;
        while acks < patterns.len() {
            let v = tokio::time::timeout(dur, conn.read_one())
                .await
                .map_err(|_| RedisError::timeout("等待 PSUBSCRIBE 确认超时"))??;
            if is_sub_ack(&v, "psubscribe") {
                acks += 1;
            } else {
                handle_pubsub_frame(v);
            }
        }
    }
    Ok(())
}

fn is_sub_ack(v: &RespValue, expected_kind: &str) -> bool {
    let items = match v {
        RespValue::Array(a) | RespValue::Push(a) => a,
        _ => return false,
    };
    items
        .first()
        .and_then(RespValue::as_string_lossy)
        .map(|k| k.eq_ignore_ascii_case(expected_kind))
        .unwrap_or(false)
}

/// 建立独立异步订阅连接，完成首批 `SUBSCRIBE`/`PSUBSCRIBE` 握手后启动后台派发循环。
pub async fn start_auto_subscribe(cfg: RedisConfig) -> Result<Arc<AutoSubHandle>, RedisError> {
    let routes = snapshot_routes();
    if routes.is_empty() {
        return Err(RedisError::invalid("未注册任何 @订阅频道 处理子程序"));
    }

    let mut exact_set = BTreeSet::new();
    let mut pattern_set = BTreeSet::new();
    for r in &routes {
        if r.is_pattern {
            pattern_set.insert(r.pattern.clone());
        } else {
            exact_set.insert(r.pattern.clone());
        }
    }
    let exact: Vec<String> = exact_set.into_iter().collect();
    let patterns: Vec<String> = pattern_set.into_iter().collect();
    let total_subs = routes.len();

    let dur = cfg.timeout();
    let mut conn = RedisConn::connect(&cfg).await?;
    send_subscriptions(&mut conn, &exact, &patterns, dur).await?;

    let (stop_tx, mut stop_rx) = watch::channel(false);
    let handle = Arc::new(AutoSubHandle {
        stop_tx,
        running: AtomicBool::new(true),
        sub_count: AtomicUsize::new(total_subs),
    });

    if let Ok(mut g) = active_controllers().lock() {
        g.retain(|h| h.is_running());
        g.push(Arc::clone(&handle));
    }

    let handle_bg = Arc::clone(&handle);
    tokio_handle().spawn(async move {
        let mut backoff_ms = 200u64;
        loop {
            tokio::select! {
                _ = stop_rx.changed() => {
                    if *stop_rx.borrow() {
                        break;
                    }
                }
                res = conn.read_one() => {
                    match res {
                        Ok(frame) => {
                            backoff_ms = 200;
                            handle_pubsub_frame(frame);
                        }
                        Err(_) => {
                            if *stop_rx.borrow() || !handle_bg.is_running() {
                                break;
                            }
                            // 断线后按退避间隔自动重连并恢复所有频道/模式订阅
                            loop {
                                tokio::select! {
                                    _ = stop_rx.changed() => {
                                        if *stop_rx.borrow() {
                                            handle_bg.running.store(false, Ordering::Release);
                                            return;
                                        }
                                    }
                                    _ = tokio::time::sleep(Duration::from_millis(backoff_ms)) => {}
                                }
                                if *stop_rx.borrow() || !handle_bg.is_running() {
                                    return;
                                }
                                match RedisConn::connect(&cfg).await {
                                    Ok(mut new_conn) => {
                                        if send_subscriptions(&mut new_conn, &exact, &patterns, cfg.timeout()).await.is_ok() {
                                            conn = new_conn;
                                            backoff_ms = 200;
                                            break;
                                        }
                                    }
                                    Err(_) => {
                                        backoff_ms = (backoff_ms * 2).min(2_000);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        handle_bg.running.store(false, Ordering::Release);
        handle_bg.sub_count.store(0, Ordering::Release);
    });

    Ok(handle)
}
