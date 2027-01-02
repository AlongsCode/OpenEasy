//! `@消费队列` / `@消费组` / `@消费流` 启动期钩子路由表、通用 `AttrHookRegRef::invoke` 回调调度
//! 与 Core NATS / JetStream 自动消费循环引擎。
//!
//! 工作模式：
//! - 仅标注 `@消费队列`（可选 `@消费组`）：建立 NATS Core 订阅（带队列组负载均衡），收到消息自动派发；
//! - 同时标注 `@消费流`：自动创建/复用 JetStream 持久化拉取消费者并启动拉取循环，
//!   子程序正常返回自动发送 `+ACK`，`@可错误` 返回错误（同步或 `@异步`）自动发送 `-NAK`；
//!   若子程序内已手动调用 `确认`/`拒绝`/`终止`，自动跳过重复确认。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Duration;

use edk::abi::{
    AttrHookRegistration, ErrorInfoData, MDataInf, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE, SDT_BIN,
    SDT_INT64, SDT_TEXT,
};
use edk::reflect::AttrHookRegRef;
use tokio::sync::{oneshot, watch};

use crate::client::NatsSession;
use crate::jetstream::{self, QueueMessageInner};
use crate::protocol::EmqError;
use crate::types::{alloc_json_box_from_str, free_json_box, tokio_handle};

// ============================================================================
// 1. Global Consumer Hook Registry
// ============================================================================

#[derive(Clone, Debug)]
pub struct ConsumerRouteEntry {
    pub subject: String,
    pub group: Option<String>,
    pub stream: Option<String>,
    pub target_id: u32,
    pub owner_name: String,
    pub target_name: String,
    /// 指向编译器静态常量区 `AttrHookRegistration` 的裸地址（进程生命周期有效）。
    pub reg_ptr: usize,
    pub is_async: bool,
    pub is_fallible: bool,
    pub param_types: Vec<u32>,
}

impl ConsumerRouteEntry {
    /// 生成 JetStream 持久化消费者名称：优先使用 `@消费组`，否则基于子程序名与 ID 生成合法 ASCII 名称。
    pub fn durable_name(&self) -> String {
        if let Some(ref g) = self.group {
            let trimmed = g.trim();
            if !trimmed.is_empty()
                && !trimmed.contains('.')
                && !trimmed.contains('*')
                && !trimmed.contains('>')
                && !trimmed.bytes().any(|b| b.is_ascii_whitespace())
            {
                return trimmed.to_string();
            }
        }
        let ascii: String = self
            .target_name
            .chars()
            .filter(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == '-')
            .collect();
        if !ascii.is_empty() {
            ascii
        } else {
            format!("emq_c_{:08x}", self.target_id)
        }
    }
}

static CONSUMER_ROUTES: OnceLock<Mutex<Vec<ConsumerRouteEntry>>> = OnceLock::new();
static ACTIVE_CONTROLLERS: OnceLock<Mutex<Vec<Arc<AutoConsumerHandle>>>> = OnceLock::new();

fn routes_lock() -> &'static Mutex<Vec<ConsumerRouteEntry>> {
    CONSUMER_ROUTES.get_or_init(|| Mutex::new(Vec::new()))
}

fn active_controllers() -> &'static Mutex<Vec<Arc<AutoConsumerHandle>>> {
    ACTIVE_CONTROLLERS.get_or_init(|| Mutex::new(Vec::new()))
}

/// 供隐藏槽位 `_队列消费钩子注册` 调用：解析 `AttrHookRegistration*` 并登记到全局消费路由表。
pub fn register_hook_from_arg(arg: &MDataInf) -> i32 {
    let Some(reg) = (unsafe { AttrHookRegRef::from_arg(arg) }) else {
        return registered_consumer_count() as i32;
    };
    register_hook_ref(reg) as i32
}

pub fn register_hook_ref(reg: AttrHookRegRef<'_>) -> usize {
    if reg.invoke_thunk().is_none() {
        return registered_consumer_count();
    }
    let subject = reg.attr_value().trim().to_string();
    if subject.is_empty() {
        return registered_consumer_count();
    }

    // 子程序级属性优先于程序集级 owner_attrs
    let group = reg
        .target_attr("消费组")
        .or_else(|| reg.target_attr("mq_group"))
        .or_else(|| reg.owner_attr("消费组"))
        .or_else(|| reg.owner_attr("mq_group"))
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty());

    let stream = reg
        .target_attr("消费流")
        .or_else(|| reg.target_attr("mq_stream"))
        .or_else(|| reg.owner_attr("消费流"))
        .or_else(|| reg.owner_attr("mq_stream"))
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty());

    let param_types: Vec<u32> = reg.params().iter().map(|p| p.type_id).collect();
    let entry = ConsumerRouteEntry {
        subject,
        group,
        stream,
        target_id: reg.target_id(),
        owner_name: reg.owner_name().to_string(),
        target_name: reg.target_name().to_string(),
        reg_ptr: (reg.as_raw() as *const AttrHookRegistration) as usize,
        is_async: reg.is_async(),
        is_fallible: reg.is_fallible(),
        param_types,
    };

    let mut list = routes_lock().lock().unwrap_or_else(|e| e.into_inner());
    let exists = list.iter().any(|e| {
        e.subject == entry.subject
            && e.group == entry.group
            && e.stream == entry.stream
            && e.target_id == entry.target_id
            && e.reg_ptr == entry.reg_ptr
    });
    if !exists {
        list.push(entry);
    }
    list.len()
}

pub fn registered_consumer_count() -> usize {
    routes_lock()
        .lock()
        .map(|g| g.len())
        .unwrap_or(0)
}

pub fn snapshot_routes() -> Vec<ConsumerRouteEntry> {
    routes_lock()
        .lock()
        .map(|g| g.clone())
        .unwrap_or_default()
}

#[cfg(test)]
pub fn clear_routes_for_test() {
    if let Ok(mut g) = routes_lock().lock() {
        g.clear();
    }
}

/// 供 `FREE_LIB_DATA` 调用：立即停止所有后台自动消费循环。
pub fn shutdown_all_auto_consumers() {
    if let Ok(mut g) = active_controllers().lock() {
        for h in g.drain(..) {
            h.stop();
        }
    }
}

// ============================================================================
// 2. Handler Argument Marshaling & Safe RAII Lifetime Guard
// ============================================================================

enum OwnedConsumerArg {
    Text(*mut c_char),
    Bin(*mut u8),
    Json(*mut c_void),
    QueueMsgBox(*mut c_void),
}

unsafe impl Send for OwnedConsumerArg {}

struct ConsumerArgsGuard {
    args: Vec<MDataInf>,
    owned: Vec<OwnedConsumerArg>,
}

// 所有裸指针均指向本守卫独占拥有的宿主堆内存，在回调完成后统一释放。
unsafe impl Send for ConsumerArgsGuard {}

impl Drop for ConsumerArgsGuard {
    fn drop(&mut self) {
        for item in self.owned.drain(..) {
            unsafe {
                match item {
                    OwnedConsumerArg::Text(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedConsumerArg::Bin(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedConsumerArg::Json(p) if !p.is_null() => free_json_box(p),
                    OwnedConsumerArg::QueueMsgBox(p) if !p.is_null() => {
                        let slot = p as *mut *mut c_void;
                        let raw = ptr::read_unaligned(slot);
                        if !raw.is_null() {
                            drop(Arc::from_raw(raw as *const QueueMessageInner));
                        }
                        edk::host::free(p);
                    }
                    _ => {}
                }
            }
        }
    }
}

fn push_msg_box_arg(
    guard: &mut ConsumerArgsGuard,
    declared_ty: u32,
    msg: &Arc<QueueMessageInner>,
) {
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut md = MDataInf::zeroed();
    md.dt_data_type = declared_ty;
    if !box_ptr.is_null() {
        unsafe {
            ptr::write_unaligned(
                box_ptr,
                Arc::into_raw(Arc::clone(msg)) as *mut c_void,
            );
        }
        md.value.compound_data = box_ptr as *mut c_void;
        guard
            .owned
            .push(OwnedConsumerArg::QueueMsgBox(box_ptr as *mut c_void));
    }
    guard.args.push(md);
}

fn push_text_arg(guard: &mut ConsumerArgsGuard, s: &str) {
    let p = edk::host::clone_text(s);
    let mut md = MDataInf::zeroed();
    md.dt_data_type = SDT_TEXT;
    md.value.text_ptr = p;
    guard.owned.push(OwnedConsumerArg::Text(p));
    guard.args.push(md);
}

fn push_bin_arg(guard: &mut ConsumerArgsGuard, data: &[u8]) {
    let p = edk::host::clone_bin(data);
    let mut md = MDataInf::zeroed();
    md.dt_data_type = SDT_BIN;
    md.value.bin_ptr = p;
    guard.owned.push(OwnedConsumerArg::Bin(p));
    guard.args.push(md);
}

fn push_json_arg(guard: &mut ConsumerArgsGuard, json_text: &str) {
    let p = unsafe { alloc_json_box_from_str(json_text) };
    let mut md = MDataInf::zeroed();
    md.dt_data_type = JSON_DATA_TYPE;
    md.value.compound_data = p;
    guard.owned.push(OwnedConsumerArg::Json(p));
    guard.args.push(md);
}

fn prepare_consumer_args(param_types: &[u32], msg: &Arc<QueueMessageInner>) -> ConsumerArgsGuard {
    let mut guard = ConsumerArgsGuard {
        args: Vec::with_capacity(param_types.len()),
        owned: Vec::with_capacity(param_types.len()),
    };
    if param_types.is_empty() {
        return guard;
    }

    if param_types.len() == 1 {
        let ty = param_types[0];
        let base = ty & !(DT_IS_VAR | DT_IS_ARY);
        match base {
            SDT_TEXT => push_text_arg(&mut guard, &msg.text()),
            SDT_BIN => push_bin_arg(&mut guard, msg.bytes()),
            JSON_DATA_TYPE => push_json_arg(&mut guard, &msg.text()),
            _ => push_msg_box_arg(&mut guard, ty, msg),
        }
        return guard;
    }

    // 2+ params:
    // - (文本型, 文本型/字节集/JSON/队列消息) => (主题, 载荷或消息对象)
    // - (队列消息, 文本型/JSON) => (消息对象, 主题或消息头JSON)
    let p0_base = param_types[0] & !(DT_IS_VAR | DT_IS_ARY);
    if p0_base == SDT_TEXT {
        push_text_arg(&mut guard, msg.subject());
        let p1_ty = param_types[1];
        let p1_base = p1_ty & !(DT_IS_VAR | DT_IS_ARY);
        match p1_base {
            SDT_TEXT => push_text_arg(&mut guard, &msg.text()),
            SDT_BIN => push_bin_arg(&mut guard, msg.bytes()),
            JSON_DATA_TYPE => push_json_arg(&mut guard, &msg.text()),
            _ => push_msg_box_arg(&mut guard, p1_ty, msg),
        }
    } else {
        match p0_base {
            SDT_BIN => push_bin_arg(&mut guard, msg.bytes()),
            JSON_DATA_TYPE => push_json_arg(&mut guard, &msg.text()),
            _ => push_msg_box_arg(&mut guard, param_types[0], msg),
        }
        let p1_ty = param_types[1];
        let p1_base = p1_ty & !(DT_IS_VAR | DT_IS_ARY);
        match p1_base {
            SDT_TEXT => push_text_arg(&mut guard, msg.subject()),
            JSON_DATA_TYPE => push_json_arg(&mut guard, &msg.headers_json()),
            SDT_BIN => push_bin_arg(&mut guard, msg.bytes()),
            _ => {
                let mut md = MDataInf::zeroed();
                md.dt_data_type = p1_ty;
                guard.args.push(md);
            }
        }
    }

    for &extra_ty in &param_types[2..] {
        let mut md = MDataInf::zeroed();
        md.dt_data_type = extra_ty;
        guard.args.push(md);
    }

    guard
}

unsafe fn extract_and_free_error_info(err: &ErrorInfoData) -> String {
    let code = { err.code };
    let em = { err.msg };
    let es = { err.source };
    let et = { err.trace };
    let msg = if em.is_null() {
        format!("handler error code={code}")
    } else {
        let s = CStr::from_ptr(em).to_string_lossy().into_owned();
        edk::host::free(em as *mut c_void);
        s
    };
    if !es.is_null() {
        edk::host::free(es as *mut c_void);
    }
    if !et.is_null() {
        edk::host::free(et as *mut c_void);
    }
    msg
}

async fn await_async_consumer_task(task_id: i64) -> Result<(), String> {
    let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
        return Ok(());
    };

    if unsafe { (avt.is_done)(task_id) != 0 } {
        let mut err = ErrorInfoData::zeroed();
        let outcome = if unsafe { (avt.take_error)(task_id, &mut err) != 0 } {
            Err(unsafe { extract_and_free_error_info(&err) })
        } else {
            Ok(())
        };
        unsafe { (avt.release_task)(task_id) };
        return outcome;
    }

    struct CbCtx {
        tx: Option<oneshot::Sender<Result<(), String>>>,
    }

    unsafe extern "C" fn on_done(tid: i64, user: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            if user.is_null() {
                return;
            }
            let mut ctx = unsafe { Box::from_raw(user as *mut CbCtx) };
            let outcome = if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
                let mut err = ErrorInfoData::zeroed();
                if unsafe { (avt.take_error)(tid, &mut err) != 0 } {
                    Err(unsafe { extract_and_free_error_info(&err) })
                } else {
                    Ok(())
                }
            } else {
                Ok(())
            };
            if let Some(tx) = ctx.tx.take() {
                let _ = tx.send(outcome);
            }
        }));
    }

    let (tx, rx) = oneshot::channel::<Result<(), String>>();
    let raw = Box::into_raw(Box::new(CbCtx { tx: Some(tx) })) as *mut c_void;
    let already_done = unsafe { (avt.on_complete)(task_id, on_done, raw) };
    if already_done != 0 {
        unsafe { on_done(task_id, raw) };
    }

    let res = rx
        .await
        .unwrap_or_else(|_| Err("异步消费者协程通道异常关闭".to_string()));
    unsafe { (avt.release_task)(task_id) };
    res
}

/// 调用目标消费处理子程序（兼容同步与 `@异步` / `@可错误`），并返回成功或错误以决定自动 ACK/NAK。
pub async fn invoke_consumer_route(
    route: &ConsumerRouteEntry,
    msg: Arc<QueueMessageInner>,
) -> Result<(), String> {
    if route.reg_ptr == 0 {
        return Err("无效的消费钩子指针".to_string());
    }
    let guard = prepare_consumer_args(&route.param_types, &msg);
    let reg_ptr = route.reg_ptr;
    let is_async = route.is_async;

    if !is_async {
        let outcome = tokio_handle()
            .spawn_blocking(move || {
                let _keep = &guard;
                let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    let Some(reg) =
                        (unsafe { AttrHookRegRef::from_ptr(reg_ptr as *const AttrHookRegistration) })
                    else {
                        return Err("无法解析 AttrHookRegistration".to_string());
                    };
                    let (status, _ret, err) = unsafe { reg.invoke(&guard.args) };
                    if status != 0 {
                        let emsg = unsafe { extract_and_free_error_info(&err) };
                        return Err(emsg);
                    }
                    // 防御性清理空错误指针
                    let _ = unsafe { extract_and_free_error_info(&err) };
                    Ok(())
                }));
                match res {
                    Ok(inner) => inner,
                    Err(_) => Err("同步消费处理器发生 panic".to_string()),
                }
            })
            .await;
        return match outcome {
            Ok(inner) => inner,
            Err(e) => Err(format!("阻塞调度消费处理器失败: {e}")),
        };
    }

    // Async handler: invoke thunk to obtain task_id, keep `guard` alive across await!
    let start_res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(reg) =
            (unsafe { AttrHookRegRef::from_ptr(reg_ptr as *const AttrHookRegistration) })
        else {
            return Err("无法解析 AttrHookRegistration".to_string());
        };
        let (status, ret, err) = unsafe { reg.invoke(&guard.args) };
        if status != 0 {
            let emsg = unsafe { extract_and_free_error_info(&err) };
            return Err(emsg);
        }
        let _ = unsafe { extract_and_free_error_info(&err) };
        if ret.dt_data_type == SDT_INT64 {
            Ok(unsafe { ret.value.int64_val })
        } else {
            Ok(0)
        }
    }));

    let task_id = match start_res {
        Ok(Ok(tid)) => tid,
        Ok(Err(e)) => return Err(e),
        Err(_) => return Err("异步消费处理器启动阶段 panic".to_string()),
    };

    let outcome = if task_id > 0 {
        await_async_consumer_task(task_id).await
    } else {
        Ok(())
    };
    drop(guard);
    outcome
}

async fn dispatch_and_auto_settle(route: &ConsumerRouteEntry, msg: Arc<QueueMessageInner>) {
    let outcome = invoke_consumer_route(route, Arc::clone(&msg)).await;
    if msg.is_jetstream_ackable() && !msg.is_settled() {
        match outcome {
            Ok(()) => {
                let _ = msg.ack_async().await;
            }
            Err(_) => {
                let _ = msg.nak_async(None).await;
            }
        }
    }
}

// ============================================================================
// 3. AutoConsumerHandle & Background Consumer Loops
// ============================================================================

pub struct AutoConsumerHandle {
    stop_tx: watch::Sender<bool>,
    running: AtomicBool,
    active_count: AtomicUsize,
    sids: Mutex<Vec<u64>>,
    session: Arc<NatsSession>,
}

impl AutoConsumerHandle {
    pub fn stop(&self) {
        if self.running.swap(false, Ordering::AcqRel) {
            self.active_count.store(0, Ordering::Release);
            let _ = self.stop_tx.send(true);
            let sids: Vec<u64> = self
                .sids
                .lock()
                .map(|mut g| g.drain(..).collect())
                .unwrap_or_default();
            if !sids.is_empty() && !self.session.is_closed() {
                let sess = Arc::clone(&self.session);
                tokio_handle().spawn(async move {
                    for sid in sids {
                        let _ = sess.unsubscribe(sid, None).await;
                    }
                });
            }
        }
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn count(&self) -> usize {
        if self.is_running() {
            self.active_count.load(Ordering::Acquire)
        } else {
            0
        }
    }
}

/// 启动全部已通过 `@消费队列` 注册的后台消费任务（Core 队列组订阅 + JetStream 持久化拉取循环）。
pub async fn start_auto_consumers(
    session: Arc<NatsSession>,
) -> Result<Arc<AutoConsumerHandle>, EmqError> {
    let routes = snapshot_routes();
    if routes.is_empty() {
        return Err(EmqError::invalid("未注册任何 @消费队列 处理子程序"));
    }

    let (stop_tx, stop_rx) = watch::channel(false);
    let mut core_subs = Vec::new();
    let mut js_workers = Vec::new();
    let mut created_sids = Vec::new();

    for route in routes {
        if let Some(stream) = route.stream.clone() {
            let durable = route.durable_name();
            // 自动创建/复用 JetStream 持久化拉取消费者
            jetstream::create_consumer(
                &session,
                &stream,
                &durable,
                Some(&route.subject),
                None,
            )
            .await?;
            js_workers.push((route, stream, durable));
        } else {
            let (sid, rx) = session
                .subscribe(&route.subject, route.group.as_deref())
                .await?;
            created_sids.push(sid);
            core_subs.push((route, rx));
        }
    }

    let total_count = core_subs.len() + js_workers.len();
    let handle = Arc::new(AutoConsumerHandle {
        stop_tx,
        running: AtomicBool::new(true),
        active_count: AtomicUsize::new(total_count),
        sids: Mutex::new(created_sids),
        session: Arc::clone(&session),
    });

    if let Ok(mut g) = active_controllers().lock() {
        g.retain(|h| h.is_running());
        g.push(Arc::clone(&handle));
    }

    // Spawn Core NATS Pub/Sub / Queue-Group consumer tasks
    for (route, mut rx) in core_subs {
        let mut stop_i = stop_rx.clone();
        let sess_i = Arc::clone(&session);
        tokio_handle().spawn(async move {
            loop {
                tokio::select! {
                    _ = stop_i.changed() => {
                        if *stop_i.borrow() {
                            break;
                        }
                    }
                    maybe_msg = rx.recv() => {
                        let Some(raw) = maybe_msg else {
                            break;
                        };
                        let msg = Arc::new(QueueMessageInner::from_nats(raw, Some(Arc::clone(&sess_i))));
                        let r_clone = route.clone();
                        tokio_handle().spawn(async move {
                            dispatch_and_auto_settle(&r_clone, msg).await;
                        });
                    }
                }
            }
        });
    }

    // Spawn JetStream durable pull consumer loops (auto +ACK on Ok, auto -NAK on Err!)
    for (route, stream, durable) in js_workers {
        let mut stop_i = stop_rx.clone();
        let sess_i = Arc::clone(&session);
        tokio_handle().spawn(async move {
            let mut backoff_ms = 100u64;
            loop {
                if *stop_i.borrow() || sess_i.is_closed() {
                    break;
                }
                let pull_res = tokio::select! {
                    _ = stop_i.changed() => {
                        if *stop_i.borrow() {
                            break;
                        }
                        continue;
                    }
                    res = jetstream::pull_message(&sess_i, &stream, &durable, Some(500)) => res,
                };
                match pull_res {
                    Ok(Some(msg)) => {
                        backoff_ms = 100;
                        dispatch_and_auto_settle(&route, msg).await;
                    }
                    Ok(None) => {
                        backoff_ms = 100;
                    }
                    Err(_) => {
                        if *stop_i.borrow() || sess_i.is_closed() {
                            break;
                        }
                        tokio::select! {
                            _ = stop_i.changed() => {
                                if *stop_i.borrow() {
                                    break;
                                }
                            }
                            _ = tokio::time::sleep(Duration::from_millis(backoff_ms)) => {}
                        }
                        backoff_ms = (backoff_ms * 2).min(1_000);
                    }
                }
            }
        });
    }

    Ok(handle)
}
