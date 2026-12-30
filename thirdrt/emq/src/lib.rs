//! 消息队列支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libemq_static.a` 同源编译）。
//!
//! 纯 Rust NATS Core + JetStream 异步消息队列支持库：
//! - 完整 NATS 线协议（`INFO`/`CONNECT`/`PING`/`PONG`/`PUB`/`HPUB`/`SUB`/`UNSUB`/`MSG`/`HMSG`/`+OK`/`-ERR`）；
//! - TLS / STARTTLS / 自定义 CA 与 mTLS（`nats://`、`tls://`、`nats+tls://`），自动断线重连与订阅恢复；
//! - JetStream 持久化流、幂等去重发布（`Nats-Msg-Id`）、持久化消费者与显式 `+ACK`/`-NAK`/`+TERM`/`+WPI`；
//! - AttrSchema v2 `hook_cmd_slot` 驱动的 `@消费队列` / `@消费组` / `@消费流` 启动期免注册自动消费。

pub mod attr_schema;
pub mod client;
pub mod commands;
pub mod consumer;
pub mod jetstream;
pub mod protocol;
pub mod types;

fn emq_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        consumer::shutdown_all_auto_consumers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "emq_ProcessNotifyLib",
    guid: "95c6b8147d0e4a62b3e94f7a2c8d1e06",
    name: "消息队列支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台纯 Rust NATS Core + JetStream 异步消息队列支持库（v1.0）：支持 TLS/mTLS、自动重连与订阅恢复、Core Pub/Sub 与队列组、收件箱请求-回复、JetStream 持久化流与 Nats-Msg-Id 去重发布、显式 +ACK/延迟 -NAK/+TERM/+WPI，以及 AttrSchema v2 hook_cmd_slot 驱动的 @消费队列/@消费组/@消费流 免注册自动消费。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: [
        "ws2_32.lib",
        "userenv.lib",
        "bcrypt.lib",
        "ntdll.lib",
        "synchronization.lib",
        "advapi32.lib",
        "crypt32.lib"
    ],
    categories: (1, "0000消息队列\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: emq_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::size_of;
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::{HashMap, HashSet, VecDeque};
    use std::ffi::CString;
    use std::sync::atomic::{AtomicI64, AtomicU64, AtomicUsize, Ordering};
    use std::sync::{Arc, Condvar, Mutex, OnceLock};
    use std::time::{Duration, Instant};

    use edk::abi::*;
    use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufReader};
    use tokio::net::TcpListener;
    use tokio::sync::{mpsc, watch};

    use crate::protocol::{nats_subject_match, NatsHeaders};

    // ========================================================================
    // 1. Mock Host Allocator + Mock AsyncVTable + Mock JsonVTable
    // ========================================================================

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    #[repr(C)]
    struct MockJsonNode {
        header: JsonHandle,
        refs: AtomicUsize,
        val: serde_json::Value,
    }

    unsafe extern "C" fn mj_create_null() -> *mut JsonHandle {
        let node = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            refs: AtomicUsize::new(1),
            val: serde_json::Value::Null,
        });
        Box::into_raw(node) as *mut JsonHandle
    }

    unsafe extern "C" fn mj_retain(h: *mut JsonHandle) -> *mut JsonHandle {
        if !h.is_null() {
            let n = &*(h as *const MockJsonNode);
            n.refs.fetch_add(1, Ordering::Relaxed);
        }
        h
    }

    unsafe extern "C" fn mj_release(h: *mut JsonHandle) {
        if !h.is_null() {
            let n = &*(h as *const MockJsonNode);
            if n.refs.fetch_sub(1, Ordering::AcqRel) == 1 {
                drop(Box::from_raw(h as *mut MockJsonNode));
            }
        }
    }

    unsafe extern "C" fn mj_deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
        if h.is_null() {
            return mj_create_null();
        }
        let src = &*(h as *const MockJsonNode);
        let node = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            refs: AtomicUsize::new(1),
            val: src.val.clone(),
        });
        Box::into_raw(node) as *mut JsonHandle
    }

    unsafe extern "C" fn mj_detach(h: *mut JsonHandle) -> *mut JsonHandle {
        h
    }

    unsafe extern "C" fn mj_kind(h: *const JsonHandle) -> JsonKind {
        if h.is_null() {
            return JsonKind::NULL;
        }
        match &(*(h as *const MockJsonNode)).val {
            serde_json::Value::Null => JsonKind::NULL,
            serde_json::Value::Bool(_) => JsonKind::BOOL,
            serde_json::Value::Number(n) if n.is_i64() => JsonKind::INT64,
            serde_json::Value::Number(_) => JsonKind::DOUBLE,
            serde_json::Value::String(_) => JsonKind::STRING,
            serde_json::Value::Array(_) => JsonKind::ARRAY,
            serde_json::Value::Object(_) => JsonKind::OBJECT,
        }
    }

    unsafe extern "C" fn mj_size(_h: *const JsonHandle) -> usize {
        0
    }
    unsafe extern "C" fn mj_equals(_a: *const JsonHandle, _b: *const JsonHandle) -> Bool {
        0
    }

    unsafe extern "C" fn mj_parse(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
        _err_cb: Option<PfnJsonSink>,
        _err_ctx: *mut c_void,
    ) -> Bool {
        if slot.is_null() || utf8.is_null() {
            return 0;
        }
        let bytes = core::slice::from_raw_parts(utf8 as *const u8, len);
        match serde_json::from_slice::<serde_json::Value>(bytes) {
            Ok(v) => {
                let old = ptr::read_unaligned(slot);
                let node = Box::new(MockJsonNode {
                    header: JsonHandle {
                        vtable: &MOCK_JSON_VTABLE,
                    },
                    refs: AtomicUsize::new(1),
                    val: v,
                });
                ptr::write_unaligned(slot, Box::into_raw(node) as *mut JsonHandle);
                if !old.is_null() {
                    mj_release(old);
                }
                1
            }
            Err(_) => 0,
        }
    }

    unsafe extern "C" fn mj_stringify(
        h: *const JsonHandle,
        _indent: i32,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        if h.is_null() {
            return 0;
        }
        let s = (*(h as *const MockJsonNode)).val.to_string();
        if let Some(cb) = out_cb {
            cb(s.as_ptr() as *const c_char, s.len(), out_ctx);
        }
        1
    }

    unsafe extern "C" fn mj_set_null(_s: *mut *mut JsonHandle) {}
    unsafe extern "C" fn mj_set_bool(_s: *mut *mut JsonHandle, _v: Bool) {}
    unsafe extern "C" fn mj_set_i64(_s: *mut *mut JsonHandle, _v: i64) {}
    unsafe extern "C" fn mj_set_u64(_s: *mut *mut JsonHandle, _v: u64) {}
    unsafe extern "C" fn mj_set_double(_s: *mut *mut JsonHandle, _v: f64) {}
    unsafe extern "C" fn mj_set_string(_s: *mut *mut JsonHandle, _u: *const c_char, _l: usize) {}
    unsafe extern "C" fn mj_set_bytes(_s: *mut *mut JsonHandle, _d: *const Byte, _l: usize) {}
    unsafe extern "C" fn mj_set_empty_array(_s: *mut *mut JsonHandle) {}
    unsafe extern "C" fn mj_set_empty_object(_s: *mut *mut JsonHandle) {}
    unsafe extern "C" fn mj_get_bool(_h: *const JsonHandle, _o: *mut Bool) -> Bool { 0 }
    unsafe extern "C" fn mj_get_i64(_h: *const JsonHandle, _o: *mut i64) -> Bool { 0 }
    unsafe extern "C" fn mj_get_u64(_h: *const JsonHandle, _o: *mut u64) -> Bool { 0 }
    unsafe extern "C" fn mj_get_double(_h: *const JsonHandle, _o: *mut f64) -> Bool { 0 }
    unsafe extern "C" fn mj_get_string(
        _h: *const JsonHandle,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_get_bytes(
        _h: *const JsonHandle,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_obj_has(_h: *const JsonHandle, _k: *const c_char, _l: usize) -> Bool {
        0
    }
    unsafe extern "C" fn mj_obj_get(
        _h: *const JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mj_obj_set(
        _s: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_obj_remove(
        _s: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_obj_key_at(
        _h: *const JsonHandle,
        _i: usize,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_obj_val_at(_h: *const JsonHandle, _i: usize) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mj_obj_merge(
        _s: *mut *mut JsonHandle,
        _src: *const JsonHandle,
        _ow: Bool,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_arr_get(_h: *const JsonHandle, _i: usize) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mj_arr_set(
        _s: *mut *mut JsonHandle,
        _i: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_arr_push(_s: *mut *mut JsonHandle, _v: *const JsonHandle) -> Bool {
        0
    }
    unsafe extern "C" fn mj_arr_insert(
        _s: *mut *mut JsonHandle,
        _i: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_arr_remove(_s: *mut *mut JsonHandle, _i: usize) -> Bool {
        0
    }
    unsafe extern "C" fn mj_path_get(
        _h: *const JsonHandle,
        _p: *const c_char,
        _l: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mj_path_set(
        _s: *mut *mut JsonHandle,
        _p: *const c_char,
        _l: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mj_path_remove(
        _s: *mut *mut JsonHandle,
        _p: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }

    static MOCK_JSON_VTABLE: JsonVTable = JsonVTable {
        abi_version: JSON_ABI_VERSION,
        struct_size: size_of::<JsonVTable>() as u32,
        create_null: mj_create_null,
        retain: mj_retain,
        release: mj_release,
        deep_clone: mj_deep_clone,
        detach: mj_detach,
        kind: mj_kind,
        size: mj_size,
        equals: mj_equals,
        parse: mj_parse,
        stringify: mj_stringify,
        set_null: mj_set_null,
        set_bool: mj_set_bool,
        set_i64: mj_set_i64,
        set_u64: mj_set_u64,
        set_double: mj_set_double,
        set_string: mj_set_string,
        set_bytes: mj_set_bytes,
        set_empty_array: mj_set_empty_array,
        set_empty_object: mj_set_empty_object,
        get_bool: mj_get_bool,
        get_i64: mj_get_i64,
        get_u64: mj_get_u64,
        get_double: mj_get_double,
        get_string: mj_get_string,
        get_bytes: mj_get_bytes,
        obj_has: mj_obj_has,
        obj_get: mj_obj_get,
        obj_set: mj_obj_set,
        obj_remove: mj_obj_remove,
        obj_key_at: mj_obj_key_at,
        obj_val_at: mj_obj_val_at,
        obj_merge: mj_obj_merge,
        arr_get: mj_arr_get,
        arr_set: mj_arr_set,
        arr_push: mj_arr_push,
        arr_insert: mj_arr_insert,
        arr_remove: mj_arr_remove,
        path_get: mj_path_get,
        path_set: mj_path_set,
        path_remove: mj_path_remove,
    };

    #[derive(Default)]
    struct MockTask {
        done: bool,
        bool_val: Option<bool>,
        text_val: Option<String>,
        i64_val: Option<i64>,
        json_val: Option<serde_json::Value>,
        compound_ptr: Option<(DataType, usize)>,
        err_code: i32,
        err_msg: Option<String>,
        released: bool,
        cbs: Vec<(PfnTaskCompleteCb, usize)>,
    }

    static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
    static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
    static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(2000);
    static RELEASED_TASK_COUNT: AtomicUsize = AtomicUsize::new(0);

    fn tasks_map() -> &'static Mutex<HashMap<i64, MockTask>> {
        MOCK_TASKS.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "C" fn mock_create_task() -> i64 {
        let tid = MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed);
        tasks_map().lock().unwrap().insert(tid, MockTask::default());
        tid
    }

    unsafe extern "C" fn mock_retain_task(_tid: i64) {}
    unsafe extern "C" fn mock_cancel_task(_tid: i64) {}

    unsafe extern "C" fn mock_release_task(tid: i64) {
        RELEASED_TASK_COUNT.fetch_add(1, Ordering::SeqCst);
        if let Some(t) = tasks_map().lock().unwrap().get_mut(&tid) {
            t.released = true;
        }
    }

    unsafe extern "C" fn mock_is_done(tid: i64) -> Bool {
        let m = tasks_map().lock().unwrap();
        if m.get(&tid).map(|t| t.done).unwrap_or(false) {
            1
        } else {
            0
        }
    }

    fn finish_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
        let cbs = {
            let mut m = tasks_map().lock().unwrap();
            if let Some(t) = m.get_mut(&tid) {
                t.done = true;
                f(t);
                core::mem::take(&mut t.cbs)
            } else {
                Vec::new()
            }
        };
        MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
        for (cb, ctx) in cbs {
            unsafe { cb(tid, ctx as *mut c_void) };
        }
    }

    unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
        if val.is_null() {
            finish_task(tid, |_| {});
            return;
        }
        let slot = ptr::read_unaligned(val);
        let dt = slot.dt_data_type;
        let json_captured = if dt == JSON_DATA_TYPE && !slot.value.compound_data.is_null() {
            let h = ptr::read_unaligned(slot.value.compound_data as *const *mut JsonHandle);
            if !h.is_null() {
                Some((*(h as *const MockJsonNode)).val.clone())
            } else {
                None
            }
        } else {
            None
        };
        finish_task(tid, |t| {
            if dt == SDT_BOOL {
                t.bool_val = Some(slot.value.bool_val != 0);
            } else if dt == SDT_INT64 {
                t.i64_val = Some(slot.value.int64_val);
            } else if dt == JSON_DATA_TYPE {
                t.json_val = json_captured;
            } else if dt != SDT_NULL {
                t.compound_ptr = Some((dt, slot.value.compound_data as usize));
            }
        });
    }

    unsafe extern "C" fn mock_complete_text(tid: i64, ptr_u8: *const u8, len: usize) {
        let s = if ptr_u8.is_null() {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(ptr_u8, len)).into_owned()
        };
        finish_task(tid, |t| t.text_val = Some(s));
    }

    unsafe extern "C" fn mock_complete_bin(_tid: i64, _ptr: *const u8, _len: usize) {
        finish_task(_tid, |_| {});
    }

    unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
        finish_task(tid, |t| t.i64_val = Some(v));
    }

    unsafe extern "C" fn mock_complete_error(
        tid: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        _src_ptr: *const u8,
        _src_len: usize,
    ) {
        let msg = if msg_ptr.is_null() {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(msg_ptr, msg_len)).into_owned()
        };
        finish_task(tid, |t| {
            t.err_code = if code == 0 { -1 } else { code };
            t.err_msg = Some(msg);
        });
    }

    unsafe extern "C" fn mock_complete_error_trace(
        tid: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
        _trace_ptr: *const u8,
        _trace_len: usize,
    ) {
        mock_complete_error(tid, code, msg_ptr, msg_len, src_ptr, src_len);
    }

    unsafe extern "C" fn mock_take_error(tid: i64, out_err: *mut ErrorInfoData) -> Bool {
        let m = tasks_map().lock().unwrap();
        let Some(t) = m.get(&tid) else {
            return 0;
        };
        if t.err_code == 0 && t.err_msg.is_none() {
            return 0;
        }
        if !out_err.is_null() {
            let mut e = ErrorInfoData::zeroed();
            e.code = if t.err_code == 0 { -1 } else { t.err_code };
            if let Some(ref s) = t.err_msg {
                e.msg = edk::host::clone_text(s);
            }
            ptr::write_unaligned(out_err, e);
        }
        1
    }

    unsafe extern "C" fn mock_on_complete(
        tid: i64,
        cb: PfnTaskCompleteCb,
        user: *mut c_void,
    ) -> Bool {
        let mut m = tasks_map().lock().unwrap();
        let Some(t) = m.get_mut(&tid) else {
            return 1;
        };
        if t.done {
            1
        } else {
            t.cbs.push((cb, user as usize));
            0
        }
    }

    unsafe extern "C" fn mock_try_poll_coro(
        _tid: i64,
        _r: PfnCoroResume,
        _h: *mut c_void,
        _o: *mut MDataInf,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_take_result(_tid: i64, _o: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_block_on(_tid: i64, _o: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_spawn_coro(_r: PfnCoroResume, _h: *mut c_void) {}
    unsafe extern "C" fn mock_spawn_blocking(_r: PfnBlockingThunk, _e: *mut c_void) -> i64 {
        0
    }
    unsafe extern "C" fn mock_sleep_ms(_ms: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_join_all(_ids: *const i64, _c: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_join_all_timeout(_ids: *const i64, _c: i32, _t: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_spawn_blocking_fallible(
        _f: PfnBlockingFallibleThunk,
        _e: *mut c_void,
    ) -> i64 {
        0
    }

    static MOCK_ASYNC_VTABLE: AsyncVTable = AsyncVTable {
        abi_version: ASYNC_ABI_VERSION,
        struct_size: size_of::<AsyncVTable>() as u32,
        create_task: mock_create_task,
        retain_task: mock_retain_task,
        release_task: mock_release_task,
        cancel_task: mock_cancel_task,
        is_done: mock_is_done,
        complete_mdata: mock_complete_mdata,
        complete_text_utf8: mock_complete_text,
        complete_bin: mock_complete_bin,
        complete_i64: mock_complete_i64,
        try_poll_coro: mock_try_poll_coro,
        take_result: mock_take_result,
        block_on: mock_block_on,
        on_complete: mock_on_complete,
        spawn_coro: mock_spawn_coro,
        spawn_blocking: mock_spawn_blocking,
        sleep_ms: mock_sleep_ms,
        join_all: mock_join_all,
        complete_error: mock_complete_error,
        take_error: mock_take_error,
        join_all_timeout: mock_join_all_timeout,
        spawn_blocking_fallible: mock_spawn_blocking_fallible,
        complete_error_trace: mock_complete_error_trace,
    };

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        if msg == NotifySys::NAS_GET_ASYNC_VTABLE {
            return notify_ptr(&MOCK_ASYNC_VTABLE);
        }
        if msg == NotifySys::NAS_GET_JSON_VTABLE {
            return notify_ptr(&MOCK_JSON_VTABLE);
        }
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    fn init_mock_host() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
    }

    struct TaskSnapshot {
        bool_val: Option<bool>,
        text_val: Option<String>,
        json_val: Option<serde_json::Value>,
        compound_ptr: Option<(DataType, usize)>,
        err_code: i32,
        err_msg: Option<String>,
    }

    fn wait_task(tid: i64) -> TaskSnapshot {
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = tasks_map().lock().unwrap();
        let deadline = Instant::now() + Duration::from_secs(5);
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            let rem = deadline.saturating_duration_since(Instant::now());
            if rem.is_zero() {
                panic!("timed out waiting for async task {tid}");
            }
            let (ng, _) = cond.wait_timeout(g, rem).unwrap();
            g = ng;
        }
        let t = g.get(&tid).expect("task exists");
        TaskSnapshot {
            bool_val: t.bool_val,
            text_val: t.text_val.clone(),
            json_val: t.json_val.clone(),
            compound_ptr: t.compound_ptr,
            err_code: t.err_code,
            err_msg: t.err_msg.clone(),
        }
    }

    fn make_text_arg(cs: &CString) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = cs.as_ptr() as *mut c_char;
        m
    }

    fn make_bin_arg(data: &[u8]) -> (MDataInf, *mut u8) {
        let p = edk::host::clone_bin(data);
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BIN;
        m.value.bin_ptr = p;
        (m, p)
    }

    fn make_i32_arg(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn make_i64_arg(v: i64) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT64;
        m.value.int64_val = v;
        m
    }

    fn make_ptr_arg(addr: usize) -> MDataInf {
        let mut m = MDataInf::zeroed();
        #[cfg(target_pointer_width = "64")]
        {
            m.dt_data_type = SDT_UINT64;
            m.value.uint64_val = addr as u64;
        }
        #[cfg(target_pointer_width = "32")]
        {
            m.dt_data_type = SDT_UINT32;
            m.value.uint_val = addr as u32;
        }
        m
    }

    fn take_ret_text(ret: &MDataInf) -> String {
        let p = unsafe { ret.value.text_ptr };
        if p.is_null() {
            return String::new();
        }
        let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
        edk::host::free(p as *mut c_void);
        s
    }

    fn take_ret_json(ret: &MDataInf) -> serde_json::Value {
        assert_eq!({ ret.dt_data_type }, JSON_DATA_TYPE);
        let bp = unsafe { ret.value.compound_data };
        assert!(!bp.is_null());
        unsafe {
            let h = ptr::read_unaligned(bp as *const *mut JsonHandle);
            let v = if h.is_null() {
                serde_json::Value::Null
            } else {
                let val = (*(h as *const MockJsonNode)).val.clone();
                mj_release(h);
                val
            };
            edk::host::free(bp);
            v
        }
    }

    // ========================================================================
    // 2. Local Mock NATS Core + JetStream TCP Server
    // ========================================================================

    #[derive(Clone)]
    struct MockSub {
        conn_id: u64,
        sid: u64,
        subject: String,
        queue_group: Option<String>,
        remaining: Option<u64>,
        tx: mpsc::UnboundedSender<Vec<u8>>,
    }

    #[derive(Clone)]
    struct JsStoredMsg {
        seq: u64,
        subject: String,
        headers: NatsHeaders,
        payload: Vec<u8>,
    }

    struct JsStream {
        name: String,
        subjects: Vec<String>,
        max_msgs: i64,
        _max_age_ns: i64,
        next_seq: u64,
        messages: Vec<JsStoredMsg>,
        dedup_ids: HashMap<String, u64>,
        consumers: HashMap<String, JsConsumer>,
    }

    struct JsConsumer {
        _durable_name: String,
        filter_subject: Option<String>,
        max_deliver: i32,
        next_cursor_seq: u64,
        deliver_counts: HashMap<u64, u32>,
        in_flight: HashSet<u64>,
        redeliver_queue: VecDeque<(u64, Instant)>,
        acked: HashSet<u64>,
        terminated: HashSet<u64>,
    }

    #[derive(Clone, Debug, PartialEq, Eq)]
    struct AckRecord {
        stream: String,
        consumer: String,
        seq: u64,
        action: String,
    }

    struct MockNatsState {
        auth_token: Option<String>,
        auth_user: Option<String>,
        auth_pass: Option<String>,
        subs: Vec<MockSub>,
        queue_rr: HashMap<String, usize>,
        streams: HashMap<String, JsStream>,
        ack_log: Vec<AckRecord>,
        conn_drops: HashMap<u64, watch::Sender<bool>>,
    }

    struct MockNatsServer {
        port: u16,
        state: Arc<Mutex<MockNatsState>>,
        accepted: Arc<AtomicUsize>,
        shutdown_tx: watch::Sender<bool>,
    }

    impl MockNatsServer {
        fn start(
            auth_token: Option<&str>,
            auth_user: Option<&str>,
            auth_pass: Option<&str>,
        ) -> Self {
            let state = Arc::new(Mutex::new(MockNatsState {
                auth_token: auth_token.map(ToString::to_string),
                auth_user: auth_user.map(ToString::to_string),
                auth_pass: auth_pass.map(ToString::to_string),
                subs: Vec::new(),
                queue_rr: HashMap::new(),
                streams: HashMap::new(),
                ack_log: Vec::new(),
                conn_drops: HashMap::new(),
            }));
            let accepted = Arc::new(AtomicUsize::new(0));
            let (shutdown_tx, mut shutdown_rx) = watch::channel(false);

            let port = types::block_on(async {
                let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
                let port = listener.local_addr().unwrap().port();
                let st_bg = Arc::clone(&state);
                let acc_bg = Arc::clone(&accepted);
                let next_cid = Arc::new(AtomicU64::new(1));

                types::tokio_handle().spawn(async move {
                    loop {
                        tokio::select! {
                            _ = shutdown_rx.changed() => {
                                if *shutdown_rx.borrow() {
                                    break;
                                }
                            }
                            res = listener.accept() => {
                                let Ok((sock, _)) = res else { break; };
                                acc_bg.fetch_add(1, Ordering::SeqCst);
                                let cid = next_cid.fetch_add(1, Ordering::Relaxed);
                                let st_c = Arc::clone(&st_bg);
                                let mut sd_c = shutdown_rx.clone();
                                types::tokio_handle().spawn(async move {
                                    let _ = handle_mock_nats_conn(sock, cid, port, st_c, &mut sd_c).await;
                                });
                            }
                        }
                    }
                });
                port
            });

            Self {
                port,
                state,
                accepted,
                shutdown_tx,
            }
        }

        fn url(&self) -> String {
            format!("nats://127.0.0.1:{}", self.port)
        }

        fn connections_accepted(&self) -> usize {
            self.accepted.load(Ordering::SeqCst)
        }

        fn drop_all_connections(&self) {
            let st = self.state.lock().unwrap();
            for tx in st.conn_drops.values() {
                let _ = tx.send(true);
            }
        }

        fn ack_log(&self) -> Vec<AckRecord> {
            self.state.lock().unwrap().ack_log.clone()
        }
    }

    impl Drop for MockNatsServer {
        fn drop(&mut self) {
            let _ = self.shutdown_tx.send(true);
            self.drop_all_connections();
        }
    }

    fn format_msg_frame(
        subject: &str,
        sid: u64,
        reply_to: Option<&str>,
        headers: &NatsHeaders,
        payload: &[u8],
    ) -> Vec<u8> {
        let mut out = Vec::with_capacity(64 + subject.len() + payload.len());
        if !headers.is_empty() {
            let hwire = headers.encode_wire();
            let total = hwire.len() + payload.len();
            if let Some(r) = reply_to {
                out.extend_from_slice(
                    format!("HMSG {subject} {sid} {r} {} {total}\r\n", hwire.len()).as_bytes(),
                );
            } else {
                out.extend_from_slice(
                    format!("HMSG {subject} {sid} {} {total}\r\n", hwire.len()).as_bytes(),
                );
            }
            out.extend_from_slice(&hwire);
            out.extend_from_slice(payload);
            out.extend_from_slice(b"\r\n");
        } else {
            if let Some(r) = reply_to {
                out.extend_from_slice(
                    format!("MSG {subject} {sid} {r} {}\r\n", payload.len()).as_bytes(),
                );
            } else {
                out.extend_from_slice(format!("MSG {subject} {sid} {}\r\n", payload.len()).as_bytes());
            }
            out.extend_from_slice(payload);
            out.extend_from_slice(b"\r\n");
        }
        out
    }

    fn send_status_hmsg(
        tx: &mpsc::UnboundedSender<Vec<u8>>,
        subject: &str,
        sid: u64,
        status: u16,
        desc: &str,
    ) {
        let mut h = NatsHeaders::new();
        h.status = Some(status);
        h.description = Some(desc.to_string());
        let frame = format_msg_frame(subject, sid, None, &h, &[]);
        let _ = tx.send(frame);
    }

    fn deliver_to_matching_subs(
        st: &mut MockNatsState,
        match_subject: &str,
        wire_subject: &str,
        reply_to: Option<&str>,
        headers: &NatsHeaders,
        payload: &[u8],
    ) -> usize {
        // Group matching subs into non-queue and per-queue-group buckets
        let mut direct_indices = Vec::new();
        let mut queue_groups: HashMap<String, Vec<usize>> = HashMap::new();
        for (i, sub) in st.subs.iter().enumerate() {
            if nats_subject_match(&sub.subject, match_subject) {
                match &sub.queue_group {
                    Some(g) => queue_groups.entry(g.clone()).or_default().push(i),
                    None => direct_indices.push(i),
                }
            }
        }

        let mut chosen = direct_indices;
        for (grp, idxs) in queue_groups {
            if !idxs.is_empty() {
                let rr = st.queue_rr.entry(grp).or_insert(0);
                let pick = idxs[*rr % idxs.len()];
                *rr = rr.wrapping_add(1);
                chosen.push(pick);
            }
        }

        let mut delivered = 0usize;
        let mut to_remove = Vec::new();
        for idx in chosen {
            let sub = &mut st.subs[idx];
            let frame = format_msg_frame(wire_subject, sub.sid, reply_to, headers, payload);
            if sub.tx.send(frame).is_ok() {
                delivered += 1;
                if let Some(ref mut rem) = sub.remaining {
                    *rem = rem.saturating_sub(1);
                    if *rem == 0 {
                        to_remove.push((sub.conn_id, sub.sid));
                    }
                }
            }
        }
        if !to_remove.is_empty() {
            st.subs
                .retain(|s| !to_remove.contains(&(s.conn_id, s.sid)));
        }
        delivered
    }

    fn try_pop_consumer_msg(
        stream: &mut JsStream,
        consumer_name: &str,
    ) -> Option<(JsStoredMsg, u32, usize)> {
        let now = Instant::now();
        let cons = stream.consumers.get_mut(consumer_name)?;

        // First check redelivery queue for entries whose delay has elapsed
        let mut ready_idx = None;
        for (i, (_seq, due)) in cons.redeliver_queue.iter().enumerate() {
            if *due <= now {
                ready_idx = Some(i);
                break;
            }
        }
        if let Some(idx) = ready_idx {
            let (seq, _) = cons.redeliver_queue.remove(idx).unwrap();
            if !cons.acked.contains(&seq) && !cons.terminated.contains(&seq) {
                let cnt = cons.deliver_counts.entry(seq).or_insert(0);
                if cons.max_deliver <= 0 || (*cnt as i32) < cons.max_deliver {
                    *cnt += 1;
                    let delivered = *cnt;
                    cons.in_flight.insert(seq);
                    if let Some(msg) = stream.messages.iter().find(|m| m.seq == seq).cloned() {
                        let pending = stream
                            .messages
                            .iter()
                            .filter(|m| m.seq >= cons.next_cursor_seq)
                            .count();
                        return Some((msg, delivered, pending));
                    }
                }
            }
        }

        // Otherwise pull next unseen message matching filter_subject
        while let Some(pos) = stream
            .messages
            .iter()
            .position(|m| m.seq >= cons.next_cursor_seq)
        {
            let msg = stream.messages[pos].clone();
            cons.next_cursor_seq = msg.seq + 1;
            if let Some(ref flt) = cons.filter_subject {
                if !nats_subject_match(flt, &msg.subject) {
                    continue;
                }
            }
            let cnt = cons.deliver_counts.entry(msg.seq).or_insert(0);
            *cnt += 1;
            let delivered = *cnt;
            cons.in_flight.insert(msg.seq);
            let pending = stream
                .messages
                .iter()
                .filter(|m| m.seq >= cons.next_cursor_seq)
                .count();
            return Some((msg, delivered, pending));
        }

        None
    }

    async fn handle_mock_nats_conn(
        sock: tokio::net::TcpStream,
        conn_id: u64,
        port: u16,
        state: Arc<Mutex<MockNatsState>>,
        shutdown_rx: &mut watch::Receiver<bool>,
    ) -> std::io::Result<()> {
        let (rd_half, mut wr_half) = sock.into_split();
        let (out_tx, mut out_rx) = mpsc::unbounded_channel::<Vec<u8>>();
        let (drop_tx, mut drop_rx) = watch::channel(false);

        state.lock().unwrap().conn_drops.insert(conn_id, drop_tx);

        // Send initial INFO frame
        let info = format!(
            "INFO {{\"server_id\":\"MOCK_NATS\",\"server_name\":\"mock\",\"version\":\"2.10.0\",\"proto\":1,\"host\":\"127.0.0.1\",\"port\":{port},\"headers\":true,\"max_payload\":1048576,\"jetstream\":true}}\r\n"
        );
        wr_half.write_all(info.as_bytes()).await?;
        wr_half.flush().await?;

        let writer = tokio::spawn(async move {
            while let Some(chunk) = out_rx.recv().await {
                if wr_half.write_all(&chunk).await.is_err() || wr_half.flush().await.is_err() {
                    break;
                }
            }
        });

        let mut reader = BufReader::new(rd_half);
        let mut line = String::new();
        loop {
            line.clear();
            let n = tokio::select! {
                _ = shutdown_rx.changed() => {
                    if *shutdown_rx.borrow() { break; }
                    continue;
                }
                _ = drop_rx.changed() => {
                    if *drop_rx.borrow() { break; }
                    continue;
                }
                r = reader.read_line(&mut line) => r?,
            };
            if n == 0 {
                break;
            }
            let trimmed = line.trim();
            if trimmed.is_empty() {
                continue;
            }
            let (op, rest) = match trimmed.split_once(|c: char| c.is_ascii_whitespace()) {
                Some((o, r)) => (o, r.trim()),
                None => (trimmed, ""),
            };

            if op.eq_ignore_ascii_case("CONNECT") {
                let parsed: serde_json::Value =
                    serde_json::from_str(rest).unwrap_or(serde_json::Value::Null);
                let auth_ok = {
                    let st = state.lock().unwrap();
                    let tok_ok = match &st.auth_token {
                        Some(exp) => parsed.get("auth_token").and_then(|v| v.as_str()) == Some(exp.as_str()),
                        None => true,
                    };
                    let user_ok = match (&st.auth_user, &st.auth_pass) {
                        (Some(eu), Some(ep)) => {
                            parsed.get("user").and_then(|v| v.as_str()) == Some(eu.as_str())
                                && parsed.get("pass").and_then(|v| v.as_str()) == Some(ep.as_str())
                        }
                        _ => true,
                    };
                    tok_ok && user_ok
                };
                if !auth_ok {
                    let _ = out_tx.send(b"-ERR 'Authorization Violation'\r\n".to_vec());
                    tokio::time::sleep(Duration::from_millis(20)).await;
                    break;
                }
            } else if op.eq_ignore_ascii_case("PING") {
                let _ = out_tx.send(b"PONG\r\n".to_vec());
            } else if op.eq_ignore_ascii_case("PONG") {
                // ignore
            } else if op.eq_ignore_ascii_case("SUB") {
                let parts: Vec<&str> = rest.split_whitespace().collect();
                let (subj, grp, sid_s) = match parts.len() {
                    2 => (parts[0], None, parts[1]),
                    3 => (parts[0], Some(parts[1].to_string()), parts[2]),
                    _ => continue,
                };
                if let Ok(sid) = sid_s.parse::<u64>() {
                    state.lock().unwrap().subs.push(MockSub {
                        conn_id,
                        sid,
                        subject: subj.to_string(),
                        queue_group: grp,
                        remaining: None,
                        tx: out_tx.clone(),
                    });
                }
            } else if op.eq_ignore_ascii_case("UNSUB") {
                let parts: Vec<&str> = rest.split_whitespace().collect();
                if let Some(sid) = parts.first().and_then(|s| s.parse::<u64>().ok()) {
                    let max = parts.get(1).and_then(|s| s.parse::<u64>().ok());
                    let mut st = state.lock().unwrap();
                    match max {
                        Some(m) if m > 0 => {
                            for sub in &mut st.subs {
                                if sub.conn_id == conn_id && sub.sid == sid {
                                    sub.remaining = Some(m);
                                }
                            }
                        }
                        _ => {
                            st.subs
                                .retain(|s| !(s.conn_id == conn_id && s.sid == sid));
                        }
                    }
                }
            } else if op.eq_ignore_ascii_case("PUB") || op.eq_ignore_ascii_case("HPUB") {
                let is_hpub = op.eq_ignore_ascii_case("HPUB");
                let parts: Vec<&str> = rest.split_whitespace().collect();
                let (subject, reply_to, hdr_len, total_len) = if is_hpub {
                    match parts.len() {
                        3 => (
                            parts[0].to_string(),
                            None,
                            parts[1].parse::<usize>().unwrap_or(0),
                            parts[2].parse::<usize>().unwrap_or(0),
                        ),
                        4 => (
                            parts[0].to_string(),
                            Some(parts[1].to_string()),
                            parts[2].parse::<usize>().unwrap_or(0),
                            parts[3].parse::<usize>().unwrap_or(0),
                        ),
                        _ => continue,
                    }
                } else {
                    match parts.len() {
                        2 => (
                            parts[0].to_string(),
                            None,
                            0,
                            parts[1].parse::<usize>().unwrap_or(0),
                        ),
                        3 => (
                            parts[0].to_string(),
                            Some(parts[1].to_string()),
                            0,
                            parts[2].parse::<usize>().unwrap_or(0),
                        ),
                        _ => continue,
                    }
                };

                let mut raw = vec![0u8; total_len];
                if total_len > 0 {
                    reader.read_exact(&mut raw).await?;
                }
                let mut crlf = [0u8; 2];
                reader.read_exact(&mut crlf).await?;

                let (headers, payload) = if is_hpub && hdr_len <= total_len {
                    let h = NatsHeaders::parse_wire(&raw[..hdr_len]).unwrap_or_default();
                    (h, raw[hdr_len..].to_vec())
                } else {
                    (NatsHeaders::new(), raw)
                };

                handle_mock_publish(&state, &subject, reply_to.as_deref(), &headers, &payload);
            }
        }

        {
            let mut st = state.lock().unwrap();
            st.subs.retain(|s| s.conn_id != conn_id);
            st.conn_drops.remove(&conn_id);
        }
        writer.abort();
        Ok(())
    }

    fn handle_mock_publish(
        state: &Arc<Mutex<MockNatsState>>,
        subject: &str,
        reply_to: Option<&str>,
        headers: &NatsHeaders,
        payload: &[u8],
    ) {
        // 1. JetStream STREAM.CREATE.<stream>
        if let Some(stream_name) = subject.strip_prefix("$JS.API.STREAM.CREATE.") {
            let mut st = state.lock().unwrap();
            let req: serde_json::Value =
                serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
            let subjects: Vec<String> = req
                .get("subjects")
                .and_then(|v| v.as_array())
                .map(|arr| {
                    arr.iter()
                        .filter_map(|x| x.as_str().map(ToString::to_string))
                        .collect()
                })
                .unwrap_or_default();
            let max_msgs = req.get("max_msgs").and_then(|v| v.as_i64()).unwrap_or(-1);
            let max_age_ns = req.get("max_age").and_then(|v| v.as_i64()).unwrap_or(0);
            st.streams.insert(
                stream_name.to_string(),
                JsStream {
                    name: stream_name.to_string(),
                    subjects: subjects.clone(),
                    max_msgs,
                    _max_age_ns: max_age_ns,
                    next_seq: 1,
                    messages: Vec::new(),
                    dedup_ids: HashMap::new(),
                    consumers: HashMap::new(),
                },
            );
            if let Some(r) = reply_to {
                let resp = serde_json::json!({
                    "type": "io.nats.jetstream.api.v1.stream_create_response",
                    "config": {
                        "name": stream_name,
                        "subjects": subjects,
                        "max_msgs": max_msgs,
                        "max_age": max_age_ns
                    },
                    "state": { "messages": 0 }
                })
                .to_string();
                deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
            }
            return;
        }

        // 2. JetStream STREAM.DELETE.<stream>
        if let Some(stream_name) = subject.strip_prefix("$JS.API.STREAM.DELETE.") {
            let mut st = state.lock().unwrap();
            let existed = st.streams.remove(stream_name).is_some();
            if let Some(r) = reply_to {
                let resp = if existed {
                    serde_json::json!({ "success": true }).to_string()
                } else {
                    serde_json::json!({
                        "error": { "code": 404, "err_code": 10059, "description": "stream not found" }
                    })
                    .to_string()
                };
                deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
            }
            return;
        }

        // 3. JetStream CONSUMER.CREATE.<stream>.<durable>
        if let Some(rest) = subject.strip_prefix("$JS.API.CONSUMER.CREATE.") {
            let mut st = state.lock().unwrap();
            let mut parts = rest.splitn(2, '.');
            let stream_name = parts.next().unwrap_or("");
            let durable_name = parts.next().unwrap_or("");
            let req: serde_json::Value =
                serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
            let cfg = req.get("config").unwrap_or(&serde_json::Value::Null);
            let filter_subject = cfg
                .get("filter_subject")
                .and_then(|v| v.as_str())
                .map(ToString::to_string);
            let max_deliver = cfg.get("max_deliver").and_then(|v| v.as_i64()).unwrap_or(-1) as i32;

            let resp = if let Some(stream) = st.streams.get_mut(stream_name) {
                stream
                    .consumers
                    .entry(durable_name.to_string())
                    .or_insert_with(|| JsConsumer {
                        _durable_name: durable_name.to_string(),
                        filter_subject: filter_subject.clone(),
                        max_deliver,
                        next_cursor_seq: 1,
                        deliver_counts: HashMap::new(),
                        in_flight: HashSet::new(),
                        redeliver_queue: VecDeque::new(),
                        acked: HashSet::new(),
                        terminated: HashSet::new(),
                    });
                serde_json::json!({
                    "stream_name": stream_name,
                    "name": durable_name,
                    "config": {
                        "durable_name": durable_name,
                        "ack_policy": "explicit",
                        "deliver_policy": "all",
                        "max_deliver": max_deliver
                    }
                })
                .to_string()
            } else {
                serde_json::json!({
                    "error": { "code": 404, "err_code": 10059, "description": "stream not found" }
                })
                .to_string()
            };
            if let Some(r) = reply_to {
                deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), resp.as_bytes());
            }
            return;
        }

        // 4. JetStream CONSUMER.MSG.NEXT.<stream>.<durable> (long-poll pull)
        if let Some(rest) = subject.strip_prefix("$JS.API.CONSUMER.MSG.NEXT.") {
            let mut parts = rest.splitn(2, '.');
            let stream_name = parts.next().unwrap_or("").to_string();
            let durable_name = parts.next().unwrap_or("").to_string();
            let Some(reply_subj) = reply_to.map(ToString::to_string) else {
                return;
            };
            let req: serde_json::Value =
                serde_json::from_slice(payload).unwrap_or(serde_json::Value::Null);
            let expires_ns = req
                .get("expires")
                .and_then(|v| v.as_u64())
                .unwrap_or(500_000_000);
            let deadline = Instant::now() + Duration::from_nanos(expires_ns);

            let st_clone = Arc::clone(state);
            types::tokio_handle().spawn(async move {
                loop {
                    let result = {
                        let mut st = st_clone.lock().unwrap();
                        if let Some(stream) = st.streams.get_mut(&stream_name) {
                            if !stream.consumers.contains_key(&durable_name) {
                                Err((404u16, "Consumer Not Found"))
                            } else if let Some((msg, delivered, pending)) =
                                try_pop_consumer_msg(stream, &durable_name)
                            {
                                let ack_subj = format!(
                                    "$JS.ACK.{stream_name}.{durable_name}.{delivered}.{}.{}.1700000000.{pending}",
                                    msg.seq, msg.seq
                                );
                                // 严格还原真实 nats-server JetStream Pull 线格式：
                                // 路由匹配 pull_inbox 的订阅 sid，但线上 MSG/HMSG 主题保留原始流主题 msg.subject！
                                deliver_to_matching_subs(
                                    &mut st,
                                    &reply_subj,
                                    &msg.subject,
                                    Some(&ack_subj),
                                    &msg.headers,
                                    &msg.payload,
                                );
                                Ok(true)
                            } else {
                                Ok(false)
                            }
                        } else {
                            Err((404u16, "Stream Not Found"))
                        }
                    };

                    match result {
                        Ok(true) => return,
                        Err((code, desc)) => {
                            let st = st_clone.lock().unwrap();
                            for sub in &st.subs {
                                if nats_subject_match(&sub.subject, &reply_subj) {
                                    send_status_hmsg(&sub.tx, &reply_subj, sub.sid, code, desc);
                                }
                            }
                            return;
                        }
                        Ok(false) => {
                            if Instant::now() >= deadline {
                                let st = st_clone.lock().unwrap();
                                for sub in &st.subs {
                                    if nats_subject_match(&sub.subject, &reply_subj) {
                                        send_status_hmsg(
                                            &sub.tx,
                                            &reply_subj,
                                            sub.sid,
                                            408,
                                            "Request Timeout",
                                        );
                                    }
                                }
                                return;
                            }
                            tokio::time::sleep(Duration::from_millis(10)).await;
                        }
                    }
                }
            });
            return;
        }

        // 5. JetStream Explicit ACK / NAK / TERM / WPI on `$JS.ACK.<stream>.<consumer>.<del>.<seq>...`
        if subject.starts_with("$JS.ACK.") {
            let tokens: Vec<&str> = subject.split('.').collect();
            if tokens.len() >= 9 {
                let stream_name = tokens[2].to_string();
                let consumer_name = tokens[3].to_string();
                let seq = tokens[5].parse::<u64>().unwrap_or(0);
                let act_text = String::from_utf8_lossy(payload).trim().to_string();
                let mut st = state.lock().unwrap();
                st.ack_log.push(AckRecord {
                    stream: stream_name.clone(),
                    consumer: consumer_name.clone(),
                    seq,
                    action: act_text.clone(),
                });
                if let Some(stream) = st.streams.get_mut(&stream_name) {
                    if let Some(cons) = stream.consumers.get_mut(&consumer_name) {
                        if act_text.starts_with("+ACK") {
                            cons.in_flight.remove(&seq);
                            cons.acked.insert(seq);
                        } else if act_text.starts_with("+TERM") {
                            cons.in_flight.remove(&seq);
                            cons.terminated.insert(seq);
                        } else if act_text.starts_with("-NAK") {
                            cons.in_flight.remove(&seq);
                            let delay_ns = act_text
                                .strip_prefix("-NAK")
                                .map(str::trim)
                                .filter(|s| s.starts_with('{'))
                                .and_then(|j| serde_json::from_str::<serde_json::Value>(j).ok())
                                .and_then(|v| v.get("delay").and_then(|d| d.as_u64()))
                                .unwrap_or(0);
                            cons.redeliver_queue
                                .push_back((seq, Instant::now() + Duration::from_nanos(delay_ns)));
                        } else if act_text.starts_with("+WPI") {
                            // keep in_flight
                        }
                    }
                }
            }
            return;
        }

        // 6. Check if subject matches any JetStream Stream (for persistent publish!)
        let mut st = state.lock().unwrap();
        let matching_stream_name = st
            .streams
            .values()
            .find(|s| s.subjects.iter().any(|p| nats_subject_match(p, subject)))
            .map(|s| s.name.clone());

        if let Some(sname) = matching_stream_name {
            let mut pub_ack: Option<String> = None;
            if let Some(stream) = st.streams.get_mut(&sname) {
                let msg_id = headers.get("Nats-Msg-Id").map(ToString::to_string);
                if let Some(ref mid) = msg_id {
                    if let Some(&existing_seq) = stream.dedup_ids.get(mid) {
                        pub_ack = Some(
                            serde_json::json!({
                                "stream": stream.name,
                                "seq": existing_seq,
                                "duplicate": true
                            })
                            .to_string(),
                        );
                    }
                }
                if pub_ack.is_none() {
                    let seq = stream.next_seq;
                    stream.next_seq += 1;
                    if let Some(mid) = msg_id {
                        stream.dedup_ids.insert(mid, seq);
                    }
                    stream.messages.push(JsStoredMsg {
                        seq,
                        subject: subject.to_string(),
                        headers: headers.clone(),
                        payload: payload.to_vec(),
                    });
                    if stream.max_msgs > 0 && (stream.messages.len() as i64) > stream.max_msgs {
                        stream.messages.remove(0);
                    }
                    pub_ack = Some(
                        serde_json::json!({
                            "stream": stream.name,
                            "seq": seq,
                            "duplicate": false
                        })
                        .to_string(),
                    );
                }
            }
            if let (Some(r), Some(ack)) = (reply_to, pub_ack) {
                deliver_to_matching_subs(&mut st, r, r, None, &NatsHeaders::new(), ack.as_bytes());
                return;
            }
        }

        // 7. Standard Core NATS delivery (with 503 No Responders for unmatched requests!)
        let delivered =
            deliver_to_matching_subs(&mut st, subject, subject, reply_to, headers, payload);
        if delivered == 0 {
            if let Some(r) = reply_to {
                for sub in &st.subs {
                    if nats_subject_match(&sub.subject, r) {
                        send_status_hmsg(&sub.tx, r, sub.sid, 503, "No Responders");
                    }
                }
            }
        }
    }

    // ========================================================================
    // Test 1: Metadata, commands.tsv 1-to-1 Parity, AttrSchema v2 & Tokio Singleton
    // ========================================================================

    #[test]
    fn verify_metadata_commands_tsv_and_attr_schema_v2() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
        assert_eq!(guid, "95c6b8147d0e4a62b3e94f7a2c8d1e06");
        assert_eq!(name, "消息队列支持库");
        assert_eq!(
            (info.major_version, info.minor_version, info.build_number),
            (1, 0, 0)
        );
        assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
        assert_eq!(
            (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
            (1, 0)
        );
        assert_eq!(info.data_type_count, 2);
        assert_eq!(info.cmd_count, 47);
        assert_eq!(commands::COMMANDS.len(), 47);

        // Verify Android OS flags promoted via with_android_commands / with_android_types
        assert_ne!(info.state.raw() & LibState::OS_ANDROID.raw(), 0);
        assert_ne!(EXPORTED_TYPES[0].state.raw() & DataTypeState::OS_ANDROID.raw(), 0);
        assert_ne!(EXPORTED_TYPES[1].state.raw() & DataTypeState::OS_ANDROID.raw(), 0);
        assert_ne!(
            EXPORTED_COMMANDS[3].info.state.raw() & CommandState::OS_ANDROID.raw(),
            0
        );

        // Verify Type 0 (消息队列客户端) & Type 1 (队列消息)
        assert_eq!(types::TYPES[0].cmd_count, 30);
        assert_eq!(types::TYPES[1].cmd_count, 16);
        assert!(commands::COMMANDS[0]
            .info
            .state
            .contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[1]
            .info
            .state
            .contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[2]
            .info
            .state
            .contains(CommandState::OBJECT_COPY));
        assert!(commands::COMMANDS[30]
            .info
            .state
            .contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[31]
            .info
            .state
            .contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[32]
            .info
            .state
            .contains(CommandState::OBJECT_COPY));

        // Verify hook command slot matches COMMANDS[MQ_CONSUMER_HOOK_SLOT]
        let hook_slot = commands::MQ_CONSUMER_HOOK_SLOT as usize;
        assert_eq!(hook_slot, 46);
        let hook_cmd = &commands::COMMANDS[hook_slot];
        assert_eq!(
            unsafe { CStr::from_ptr(hook_cmd.info.name).to_str().unwrap() },
            "_队列消费钩子注册"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(hook_cmd.symbol).to_str().unwrap() },
            "emq_fnConsumerHookRegister"
        );
        assert!(hook_cmd.info.state.contains(CommandState::HIDDEN));

        // Verify AttrSchema v2 via NAS_GET_ATTR_SCHEMA
        let ret_ptr = emq_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
        unsafe {
            let tbl = &*(ret_ptr as *const AttrSchemaTable);
            assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
            assert_eq!(tbl.struct_size, size_of::<AttrSchemaTable>() as u32);
            assert_eq!(tbl.item_size, size_of::<AttrSchemaItem>() as u32);
            assert_eq!(tbl.count, 3);
            let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);

            // Item 0: @消费队列
            assert_eq!(CStr::from_ptr(items[0].name_utf8).to_str().unwrap(), "消费队列");
            assert_eq!(
                CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(),
                "mq_consumer"
            );
            assert_eq!(CStr::from_ptr(items[0].group_utf8).to_str().unwrap(), "消息队列");
            assert_eq!(items[0].target_mask, attr_target_mask::HANDLER);
            assert_eq!(
                items[0].flags,
                attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
            );
            assert_eq!(items[0].hook_cmd_slot, commands::MQ_CONSUMER_HOOK_SLOT);
            assert_eq!(
                items[0].hook_flags,
                attr_hook_flags::STARTUP_REGISTER
                    | attr_hook_flags::ALLOW_ASYNC
                    | attr_hook_flags::ALLOW_FALLIBLE
                    | attr_hook_flags::PASS_OWNER_ATTRS
            );

            // Item 1: @消费组
            assert_eq!(CStr::from_ptr(items[1].name_utf8).to_str().unwrap(), "消费组");
            assert_eq!(CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(), "mq_group");
            assert_eq!(
                items[1].target_mask,
                attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY
            );
            assert_eq!(items[1].hook_cmd_slot, NO_HOOK_CMD_SLOT);

            // Item 2: @消费流
            assert_eq!(CStr::from_ptr(items[2].name_utf8).to_str().unwrap(), "消费流");
            assert_eq!(CStr::from_ptr(items[2].alias_utf8).to_str().unwrap(), "mq_stream");
            assert_eq!(
                items[2].target_mask,
                attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY
            );
            assert_eq!(items[2].hook_cmd_slot, NO_HOOK_CMD_SLOT);
        }

        // Verify commands.tsv 1-to-1 symbol parity
        let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
        let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
        let rows: Vec<Vec<&str>> = tsv
            .lines()
            .skip(1)
            .filter(|l| !l.trim().is_empty())
            .map(|l| l.split('\t').collect())
            .collect();
        assert_eq!(rows.len(), commands::COMMANDS.len());
        for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
            let sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
            let cname = unsafe { CStr::from_ptr(cmd.info.name).to_str().unwrap() };
            assert!(sym.starts_with("emq_fn"), "symbol {sym} must start with emq_fn");
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
            assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
        }

        // Verify Tokio singleton & Rustls provider idempotency
        let rt1 = types::tokio_rt();
        let rt2 = types::tokio_rt();
        assert!(core::ptr::eq(rt1, rt2));
        types::ensure_rustls_provider();
        types::ensure_rustls_provider();
    }

    // ========================================================================
    // Test 2: URL Parser, Wire Codec, Header Parsing & Subject Matching
    // ========================================================================

    #[test]
    fn url_parser_wire_codec_and_subject_matching() {
        let c1 = protocol::parse_nats_url("127.0.0.1:4223", None).unwrap();
        assert_eq!(c1.primary().host, "127.0.0.1");
        assert_eq!(c1.primary().port, 4223);
        assert!(!c1.primary().tls);

        let c2 = protocol::parse_nats_url("nats://tok%40123@10.0.0.1:4222?timeout=2500", None)
            .unwrap();
        assert_eq!(c2.primary().token.as_deref(), Some("tok@123"));
        assert_eq!(c2.timeout_ms, 2500);

        let c3 = protocol::parse_nats_url(
            "nats+tls://alice:s3cr3t@[::1]:4443?insecure=1&tls_first=1,tls://backup:4222",
            Some(9000),
        )
        .unwrap();
        assert_eq!(c3.servers.len(), 2);
        assert!(c3.primary().tls);
        assert!(c3.tls_insecure);
        assert!(c3.tls_first);
        assert_eq!(c3.primary().user.as_deref(), Some("alice"));
        assert_eq!(c3.primary().pass.as_deref(), Some("s3cr3t"));
        assert_eq!(c3.primary().host, "::1");
        assert_eq!(c3.primary().port, 4443);
        assert_eq!(c3.timeout_ms, 9000);

        // NATS wire frames including binary CRLF/NUL payload & HMSG headers
        let hdr_wire = b"NATS/1.0\r\nNats-Msg-Id: id-42\r\nX-Trace: abc\r\n\r\n";
        let bin_body = b"a\r\n\0b\r\n";
        let mut wire = Vec::new();
        wire.extend_from_slice(b"INFO {\"server_id\":\"S1\",\"jetstream\":true}\r\n");
        wire.extend_from_slice(b"PING\r\nPONG\r\n+OK\r\n-ERR 'Slow Consumer'\r\n");
        wire.extend_from_slice(
            format!("MSG raw.bin 9 {}\r\n", bin_body.len()).as_bytes(),
        );
        wire.extend_from_slice(bin_body);
        wire.extend_from_slice(b"\r\n");
        wire.extend_from_slice(
            format!(
                "HMSG orders.new 12 $JS.ACK.ORD.W.1.77.77.1000.0 {} {}\r\n",
                hdr_wire.len(),
                hdr_wire.len() + 5
            )
            .as_bytes(),
        );
        wire.extend_from_slice(hdr_wire);
        wire.extend_from_slice(b"hello\r\n");

        types::block_on(async {
            let mut r = BufReader::new(wire.as_slice());
            assert!(matches!(
                protocol::read_server_op(&mut r).await.unwrap(),
                protocol::ServerOp::Info(info) if info.server_id == "S1" && info.jetstream
            ));
            assert!(matches!(
                protocol::read_server_op(&mut r).await.unwrap(),
                protocol::ServerOp::Ping
            ));
            assert!(matches!(
                protocol::read_server_op(&mut r).await.unwrap(),
                protocol::ServerOp::Pong
            ));
            assert!(matches!(
                protocol::read_server_op(&mut r).await.unwrap(),
                protocol::ServerOp::Ok
            ));
            assert!(matches!(
                protocol::read_server_op(&mut r).await.unwrap(),
                protocol::ServerOp::Err(ref e) if e == "Slow Consumer"
            ));
            match protocol::read_server_op(&mut r).await.unwrap() {
                protocol::ServerOp::Msg(m) => {
                    assert_eq!(m.subject, "raw.bin");
                    assert_eq!(m.sid, 9);
                    assert_eq!(m.payload, bin_body);
                }
                other => panic!("expected MSG, got {other:?}"),
            }
            match protocol::read_server_op(&mut r).await.unwrap() {
                protocol::ServerOp::Msg(m) => {
                    assert_eq!(m.subject, "orders.new");
                    assert_eq!(m.headers.get("Nats-Msg-Id"), Some("id-42"));
                    assert_eq!(m.headers.get("X-Trace"), Some("abc"));
                    assert_eq!(m.payload, b"hello");
                    assert_eq!(m.jetstream_sequence(), 77);
                }
                other => panic!("expected HMSG, got {other:?}"),
            }
        });

        // 11-token domain JetStream ACK reply subject sequence extraction
        assert_eq!(
            protocol::parse_js_ack_sequence("$JS.ACK.dom.acc.ORD.C1.2.1234.55.9999.0"),
            Some(1234)
        );

        // NATS wildcard matching
        assert!(nats_subject_match("orders.*", "orders.created"));
        assert!(!nats_subject_match("orders.*", "orders.us.created"));
        assert!(nats_subject_match("orders.>", "orders.us.created"));
        assert!(!nats_subject_match("orders.>", "orders"));
        assert!(nats_subject_match("a.*.c.>", "a.b.c.d.e"));
    }

    // ========================================================================
    // Test 3: Handshake/Auth, PUB/HPUB/SUB/UNSUB, Queue Groups, Request-Reply & Auto-Reconnect
    // ========================================================================

    #[test]
    fn nats_core_handshake_auth_pubsub_queue_group_and_request_reply() {
        let srv = MockNatsServer::start(None, Some("nats_user"), Some("nats_pass"));
        let cli1 = client::MqClientInner::new();
        let cli2 = client::MqClientInner::new();

        // Wrong credentials fail cleanly
        assert!(!cli1.connect_sync(
            &format!("nats://nats_user:wrong@127.0.0.1:{}", srv.port),
            Some(2000)
        ));
        assert!(!cli1.is_connected());
        assert!(cli1.last_error().contains("Authorization"));

        // Correct user+pass connects and pings
        let ok_url = format!("nats://nats_user:nats_pass@127.0.0.1:{}", srv.port);
        assert!(cli1.connect_sync(&ok_url, Some(3000)));
        assert!(cli2.connect_sync(&ok_url, Some(3000)));
        assert!(cli1.is_connected());
        assert!(cli1.ping_sync());

        // Subscribe with HPUB headers + binary payload safety
        let sid_bin = cli1.subscribe_sync("bin.*", None);
        assert!(sid_bin > 0);
        let bin_data = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 0];
        assert!(cli2.publish_bytes_sync(
            "bin.packet",
            &bin_data,
            None,
            Some(r#"{"X-Env":"prod","X-Seq":"9"}"#)
        ));
        let received = cli1.next_sub_msg_sync(sid_bin, Some(2000));
        assert!(received.is_valid());
        assert_eq!(received.subject(), "bin.packet");
        assert_eq!(received.bytes(), bin_data.as_slice());
        let hjson: serde_json::Value = serde_json::from_str(&received.headers_json()).unwrap();
        assert_eq!(hjson["X-Env"], "prod");
        assert_eq!(hjson["X-Seq"], "9");
        assert!(cli1.unsubscribe_sync(sid_bin, None));

        // Queue group load balancing across cli1 & cli2
        let q1 = cli1.subscribe_sync("jobs.run", Some("workers"));
        let q2 = cli2.subscribe_sync("jobs.run", Some("workers"));
        assert!(q1 > 0 && q2 > 0);
        for i in 0..4 {
            assert!(cli1.publish_bytes_sync(
                "jobs.run",
                format!("job-{i}").as_bytes(),
                None,
                None
            ));
        }
        let mut got1 = Vec::new();
        let mut got2 = Vec::new();
        for _ in 0..2 {
            let m1 = cli1.next_sub_msg_sync(q1, Some(1000));
            assert!(m1.is_valid());
            got1.push(m1.text());
            let m2 = cli2.next_sub_msg_sync(q2, Some(1000));
            assert!(m2.is_valid());
            got2.push(m2.text());
        }
        assert_eq!(got1.len(), 2);
        assert_eq!(got2.len(), 2);
        // No extra duplicates left in either queue
        assert!(!cli1.next_sub_msg_sync(q1, Some(80)).is_valid());
        assert!(!cli2.next_sub_msg_sync(q2, Some(80)).is_valid());

        // Request-Reply with responder + 503 No Responders check
        assert_eq!(cli1.request_text_sync("rpc.nobody", "ping", Some(1000)), "");
        assert!(cli1.last_error().contains("503"));

        let rpc_sid = cli2.subscribe_sync("rpc.echo", None);
        let cli2_arc = Arc::new(cli2);
        let responder_cli = Arc::clone(&cli2_arc);
        let resp_thr = std::thread::spawn(move || {
            let req = responder_cli.next_sub_msg_sync(rpc_sid, Some(3000));
            assert!(req.is_valid());
            assert!(req.reply_sync(&format!("echo:{}", req.text())));
        });
        assert_eq!(
            cli1.request_text_sync("rpc.echo", "你好NATS", Some(3000)),
            "echo:你好NATS"
        );
        resp_thr.join().unwrap();

        // Auto-reconnect + automatic subscription restoration after forced drop
        let recon_sid = cli1.subscribe_sync("after.drop", None);
        let conns_before = srv.connections_accepted();
        srv.drop_all_connections();
        let deadline = Instant::now() + Duration::from_secs(3);
        while Instant::now() < deadline {
            if srv.connections_accepted() > conns_before && cli1.is_connected() {
                break;
            }
            std::thread::sleep(Duration::from_millis(25));
        }
        assert!(cli1.is_connected(), "client should auto-reconnect after TCP drop");
        assert!(cli1.ping_sync());
        assert!(cli1.publish_bytes_sync("after.drop", b"recovered!", None, None));
        let rec_msg = cli1.next_sub_msg_sync(recon_sid, Some(2000));
        assert!(rec_msg.is_valid());
        assert_eq!(rec_msg.text(), "recovered!");

        cli1.close();
        cli2_arc.close();
    }

    // ========================================================================
    // Test 4: JetStream Stream, Deduplicated Persistent Publish, Pull & ACK/NAK/TERM/WPI
    // ========================================================================

    #[test]
    fn jetstream_stream_dedup_publish_pull_and_ack_nak_term_wpi() {
        let srv = MockNatsServer::start(Some("js-secret-tok"), None, None);
        let cli = client::MqClientInner::new();

        // Token auth check
        assert!(!cli.connect_sync(&format!("nats://bad-tok@127.0.0.1:{}", srv.port), Some(2000)));
        assert!(cli.connect_sync(
            &format!("nats://js-secret-tok@127.0.0.1:{}", srv.port),
            Some(3000)
        ));

        // 1. Create Stream
        assert!(cli.create_stream_sync(
            "ORDERS",
            r#"["orders.*"]"#,
            Some(1000),
            Some(3600)
        ));

        // 2. Persistent Publish + Nats-Msg-Id deduplication
        let ack1_s = cli.jet_publish_sync(
            "orders.created",
            r#"{"order_id":101,"amount":88.5}"#,
            Some("ord-101"),
        );
        let ack1: serde_json::Value = serde_json::from_str(&ack1_s).unwrap();
        assert_eq!(ack1["stream"], "ORDERS");
        assert_eq!(ack1["seq"], 1);
        assert_eq!(ack1["duplicate"], false);

        // Duplicate publish with same Nats-Msg-Id returns duplicate=true & same seq!
        let ack1_dup_s = cli.jet_publish_sync(
            "orders.created",
            r#"{"order_id":101,"amount":88.5}"#,
            Some("ord-101"),
        );
        let ack1_dup: serde_json::Value = serde_json::from_str(&ack1_dup_s).unwrap();
        assert_eq!(ack1_dup["seq"], 1);
        assert_eq!(ack1_dup["duplicate"], true);

        let ack2_s = cli.jet_publish_sync("orders.created", r#"{"order_id":102}"#, Some("ord-102"));
        let ack2: serde_json::Value = serde_json::from_str(&ack2_s).unwrap();
        assert_eq!(ack2["seq"], 2);
        assert_eq!(ack2["duplicate"], false);

        // 3. Create Durable Consumer
        assert!(cli.create_consumer_sync(
            "ORDERS",
            "billing",
            Some("orders.created"),
            Some(5)
        ));

        // 4. Pull msg 1 -> +WPI -> delayed -NAK {"delay": 60ms} -> re-pull -> +ACK
        let m1 = cli.pull_message_sync("ORDERS", "billing", Some(2000));
        assert!(m1.is_valid());
        assert_eq!(m1.subject(), "orders.created");
        assert_eq!(m1.sequence(), 1);
        assert_eq!(m1.text(), r#"{"order_id":101,"amount":88.5}"#);
        assert!(m1.in_progress_sync()); // +WPI
        assert!(!m1.is_settled());
        assert!(m1.nak_sync(Some(60))); // -NAK {"delay":60000000}
        assert!(m1.is_settled());

        // Pull next gets msg 2 while msg 1 is in delayed redelivery; +TERM msg 2 (dead-letter!)
        let m2 = cli.pull_message_sync("ORDERS", "billing", Some(2000));
        assert!(m2.is_valid());
        assert_eq!(m2.sequence(), 2);
        assert!(m2.term_sync()); // +TERM

        // Wait for delayed redelivery of msg 1 & explicitly +ACK it
        let m1_redel = cli.pull_message_sync("ORDERS", "billing", Some(2000));
        assert!(m1_redel.is_valid());
        assert_eq!(m1_redel.sequence(), 1);
        assert!(m1_redel.ack_sync()); // +ACK

        // Flush & verify empty pull returns invalid message (no redelivery of ACKed or TERMed msgs!)
        assert!(cli.ping_sync());
        let empty = cli.pull_message_sync("ORDERS", "billing", Some(120));
        assert!(!empty.is_valid());

        // Verify exact wire ACK/WPI/NAK-delay/TERM records observed on server
        let log = srv.ack_log();
        assert!(log
            .iter()
            .any(|r| r.seq == 1 && r.action == "+WPI"));
        assert!(log
            .iter()
            .any(|r| r.seq == 1 && r.action == r#"-NAK {"delay":60000000}"#));
        assert!(log
            .iter()
            .any(|r| r.seq == 2 && r.action == "+TERM"));
        assert!(log
            .iter()
            .any(|r| r.seq == 1 && r.action == "+ACK"));

        // 5. Delete Stream
        assert!(cli.delete_stream_sync("ORDERS"));
        assert!(!cli.delete_stream_sync("ORDERS"));
        cli.close();
    }

    // ========================================================================
    // Test 5: Declarative `@消费队列` / `@消费组` / `@消费流` Hooks (Sync/Async + Auto ACK/NAK)
    // ========================================================================

    static HOOK_LOG: OnceLock<Mutex<Vec<(String, String, i64)>>> = OnceLock::new();

    fn hook_log() -> &'static Mutex<Vec<(String, String, i64)>> {
        HOOK_LOG.get_or_init(|| Mutex::new(Vec::new()))
    }

    unsafe extern "C" fn core_text_consumer_thunk(
        argc: i32,
        args: *const MDataInf,
        _out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 2 || args.is_null() {
            return -1;
        }
        let s0 = ptr::read_unaligned(args);
        let s1 = ptr::read_unaligned(args.add(1));
        let subj = CStr::from_ptr(s0.value.text_ptr).to_string_lossy().into_owned();
        let body = CStr::from_ptr(s1.value.text_ptr).to_string_lossy().into_owned();
        hook_log()
            .lock()
            .unwrap()
            .push(("core_sync".into(), format!("{subj}:{body}"), 0));
        0
    }

    unsafe extern "C" fn js_sync_ok_thunk(
        argc: i32,
        args: *const MDataInf,
        _out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = ptr::read_unaligned(args);
        let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
        hook_log()
            .lock()
            .unwrap()
            .push(("js_sync_ok".into(), msg.text(), msg.sequence()));
        0 // success -> auto +ACK!
    }

    unsafe extern "C" fn js_sync_fail_thunk(
        argc: i32,
        args: *const MDataInf,
        _out_ret: *mut MDataInf,
        out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = ptr::read_unaligned(args);
        let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
        hook_log()
            .lock()
            .unwrap()
            .push(("js_sync_fail".into(), msg.text(), msg.sequence()));
        if !out_err.is_null() {
            let mut e = ErrorInfoData::zeroed();
            e.code = 500;
            e.msg = edk::host::clone_text("sync db failure");
            ptr::write_unaligned(out_err as *mut ErrorInfoData, e);
        }
        1 // @可错误 error -> auto -NAK!
    }

    unsafe extern "C" fn js_async_ok_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = ptr::read_unaligned(args);
        let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
        let tid = mock_create_task();
        types::tokio_handle().spawn(async move {
            tokio::time::sleep(Duration::from_millis(15)).await;
            hook_log()
                .lock()
                .unwrap()
                .push(("js_async_ok".into(), msg.text(), msg.sequence()));
            finish_task(tid, |_| {});
        });
        if !out_ret.is_null() {
            let mut r = MDataInf::zeroed();
            r.dt_data_type = SDT_INT64;
            r.value.int64_val = tid;
            ptr::write_unaligned(out_ret, r);
        }
        0
    }

    unsafe extern "C" fn js_async_fail_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = ptr::read_unaligned(args);
        let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
        let tid = mock_create_task();
        types::tokio_handle().spawn(async move {
            tokio::time::sleep(Duration::from_millis(15)).await;
            hook_log()
                .lock()
                .unwrap()
                .push(("js_async_fail".into(), msg.text(), msg.sequence()));
            let emsg = b"async transient error";
            mock_complete_error(tid, 503, emsg.as_ptr(), emsg.len(), ptr::null(), 0);
        });
        if !out_ret.is_null() {
            let mut r = MDataInf::zeroed();
            r.dt_data_type = SDT_INT64;
            r.value.int64_val = tid;
            ptr::write_unaligned(out_ret, r);
        }
        0
    }

    static TWO_TEXT_PARAMS: [AttrHookParamDesc; 2] = [
        AttrHookParamDesc {
            name_utf8: c"主题".as_ptr(),
            struct_desc: ptr::null(),
            attrs: ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        },
        AttrHookParamDesc {
            name_utf8: c"消息".as_ptr(),
            struct_desc: ptr::null(),
            attrs: ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        },
    ];

    static ONE_MSG_PARAM: [AttrHookParamDesc; 1] = [AttrHookParamDesc {
        name_utf8: c"消息".as_ptr(),
        struct_desc: ptr::null(),
        attrs: ptr::null(),
        type_id: (2 << 16) | 2, // library data type 队列消息
        attr_count: 0,
    }];

    static OWNER_GROUP_ATTRS: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费组".as_ptr(),
        value_utf8: c"\"core-workers\"".as_ptr(),
    }];

    static OWNER_STREAM_ATTRS: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费流".as_ptr(),
        value_utf8: c"\"AUTO_JS\"".as_ptr(),
    }];

    static TARGET_GROUP_SYNC_OK: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费组".as_ptr(),
        value_utf8: c"\"c_sync_ok\"".as_ptr(),
    }];

    static TARGET_GROUP_SYNC_FAIL: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费组".as_ptr(),
        value_utf8: c"\"c_sync_fail\"".as_ptr(),
    }];

    static TARGET_GROUP_ASYNC_OK: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费组".as_ptr(),
        value_utf8: c"\"c_async_ok\"".as_ptr(),
    }];

    static TARGET_GROUP_ASYNC_FAIL: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"消费组".as_ptr(),
        value_utf8: c"\"c_async_fail\"".as_ptr(),
    }];

    static REG_CORE_GROUP: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"消费队列".as_ptr(),
        attr_value_utf8: c"\"events.*\"".as_ptr(),
        owner_name_utf8: c"事件程序集".as_ptr(),
        target_name_utf8: c"处理核心事件".as_ptr(),
        owner_attrs: OWNER_GROUP_ATTRS.as_ptr(),
        target_attrs: ptr::null(),
        params: TWO_TEXT_PARAMS.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(core_text_consumer_thunk),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::NONE,
        target_id: 0x0400_2001,
        owner_attr_count: 1,
        target_attr_count: 0,
        param_count: 2,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    static REG_JS_SYNC_OK: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"消费队列".as_ptr(),
        attr_value_utf8: c"\"js.ok\"".as_ptr(),
        owner_name_utf8: c"订单程序集".as_ptr(),
        target_name_utf8: c"同步成功消费".as_ptr(),
        owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
        target_attrs: TARGET_GROUP_SYNC_OK.as_ptr(),
        params: ONE_MSG_PARAM.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(js_sync_ok_thunk),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::IS_FALLIBLE,
        target_id: 0x0400_2002,
        owner_attr_count: 1,
        target_attr_count: 1,
        param_count: 1,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    static REG_JS_SYNC_FAIL: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"消费队列".as_ptr(),
        attr_value_utf8: c"\"js.fail\"".as_ptr(),
        owner_name_utf8: c"订单程序集".as_ptr(),
        target_name_utf8: c"同步失败消费".as_ptr(),
        owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
        target_attrs: TARGET_GROUP_SYNC_FAIL.as_ptr(),
        params: ONE_MSG_PARAM.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(js_sync_fail_thunk),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::IS_FALLIBLE,
        target_id: 0x0400_2003,
        owner_attr_count: 1,
        target_attr_count: 1,
        param_count: 1,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    static REG_JS_ASYNC_OK: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"消费队列".as_ptr(),
        attr_value_utf8: c"\"js.aok\"".as_ptr(),
        owner_name_utf8: c"订单程序集".as_ptr(),
        target_name_utf8: c"异步成功消费".as_ptr(),
        owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
        target_attrs: TARGET_GROUP_ASYNC_OK.as_ptr(),
        params: ONE_MSG_PARAM.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(js_async_ok_thunk),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
        target_id: 0x0400_2004,
        owner_attr_count: 1,
        target_attr_count: 1,
        param_count: 1,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    static REG_JS_ASYNC_FAIL: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"消费队列".as_ptr(),
        attr_value_utf8: c"\"js.afail\"".as_ptr(),
        owner_name_utf8: c"订单程序集".as_ptr(),
        target_name_utf8: c"异步失败消费".as_ptr(),
        owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
        target_attrs: TARGET_GROUP_ASYNC_FAIL.as_ptr(),
        params: ONE_MSG_PARAM.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(js_async_fail_thunk),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
        target_id: 0x0400_2005,
        owner_attr_count: 1,
        target_attr_count: 1,
        param_count: 1,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    #[test]
    fn declarative_mq_consumer_hooks_core_and_jetstream_auto_ack_nak() {
        init_mock_host();
        consumer::clear_routes_for_test();
        hook_log().lock().unwrap().clear();
        let released_before = RELEASED_TASK_COUNT.load(Ordering::SeqCst);

        let srv = MockNatsServer::start(None, None, None);
        let mut ret = MDataInf::zeroed();

        unsafe {
            // 1. Simulate easycl startup calling `_队列消费钩子注册` (slot 46)
            for (i, reg) in [
                &REG_CORE_GROUP,
                &REG_JS_SYNC_OK,
                &REG_JS_SYNC_FAIL,
                &REG_JS_ASYNC_OK,
                &REG_JS_ASYNC_FAIL,
            ]
            .iter()
            .enumerate()
            {
                let mut arg = make_ptr_arg((*reg) as *const AttrHookRegistration as usize);
                (commands::COMMANDS[commands::MQ_CONSUMER_HOOK_SLOT as usize].func)(
                    &mut ret,
                    1,
                    &mut arg,
                );
                assert_eq!({ ret.value.int_val }, (i + 1) as i32);
            }

            // 2. Construct & connect client via EDK ABI
            let mut cli_obj_slot: *mut c_void = ptr::null_mut();
            let mut cli_slot_ptr: *mut c_void =
                (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
            self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
            let url_cs = CString::new(srv.url()).unwrap();
            let mut cargs = [self_arg, make_text_arg(&url_cs)];
            (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // 3. Create AUTO_JS stream covering js.*
            let sname = CString::new("AUTO_JS").unwrap();
            let subjs = CString::new(r#"["js.*"]"#).unwrap();
            let mut cr_args = [self_arg, make_text_arg(&sname), make_text_arg(&subjs)];
            (commands::COMMANDS[20].func)(&mut ret, 3, cr_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Limit max_deliver=1 on the two failing consumers so they don't loop infinitely on -NAK
            for cname in ["c_sync_fail", "c_async_fail"] {
                let filt = if cname == "c_sync_fail" {
                    "js.fail"
                } else {
                    "js.afail"
                };
                let c_cs = CString::new(cname).unwrap();
                let f_cs = CString::new(filt).unwrap();
                let mut cc_args = [
                    self_arg,
                    make_text_arg(&sname),
                    make_text_arg(&c_cs),
                    make_text_arg(&f_cs),
                    make_i32_arg(1),
                ];
                (commands::COMMANDS[24].func)(&mut ret, 5, cc_args.as_mut_ptr());
                assert_eq!({ ret.value.bool_val }, 1);
            }

            // 4. Start auto-consumers (slot 27) & verify count (slot 29)
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[29].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.int_val }, 5);

            // 5. Publish core event + 4 JetStream messages
            let c_subj = CString::new("events.login").unwrap();
            let c_body = CString::new("u=alice").unwrap();
            let mut p_core = [self_arg, make_text_arg(&c_subj), make_text_arg(&c_body)];
            (commands::COMMANDS[9].func)(&mut ret, 3, p_core.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            for (subj, body) in [
                ("js.ok", "payload-sync-ok"),
                ("js.fail", "payload-sync-fail"),
                ("js.aok", "payload-async-ok"),
                ("js.afail", "payload-async-fail"),
            ] {
                let s_cs = CString::new(subj).unwrap();
                let b_cs = CString::new(body).unwrap();
                let mut jp = [self_arg, make_text_arg(&s_cs), make_text_arg(&b_cs)];
                (commands::COMMANDS[22].func)(&mut ret, 3, jp.as_mut_ptr());
                let ack = take_ret_json(&ret);
                assert_eq!(ack["stream"], "AUTO_JS");
            }

            // 6. Wait for all 5 handlers & 4 auto ACK/NAK frames to settle
            let deadline = Instant::now() + Duration::from_secs(4);
            while Instant::now() < deadline {
                let log_len = hook_log().lock().unwrap().len();
                let ack_len = srv.ack_log().len();
                let rel = RELEASED_TASK_COUNT.load(Ordering::SeqCst);
                if log_len >= 5 && ack_len >= 4 && rel >= released_before + 2 {
                    break;
                }
                std::thread::sleep(Duration::from_millis(15));
            }

            let hlog = hook_log().lock().unwrap().clone();
            assert!(hlog.contains(&("core_sync".into(), "events.login:u=alice".into(), 0)));
            assert!(hlog.contains(&("js_sync_ok".into(), "payload-sync-ok".into(), 1)));
            assert!(hlog.contains(&("js_sync_fail".into(), "payload-sync-fail".into(), 2)));
            assert!(hlog.contains(&("js_async_ok".into(), "payload-async-ok".into(), 3)));
            assert!(hlog.contains(&("js_async_fail".into(), "payload-async-fail".into(), 4)));

            let acks = srv.ack_log();
            assert!(
                acks.iter()
                    .any(|r| r.consumer == "c_sync_ok" && r.seq == 1 && r.action == "+ACK"),
                "sync Ok handler must auto-send +ACK; got {acks:?}"
            );
            assert!(
                acks.iter()
                    .any(|r| r.consumer == "c_sync_fail" && r.seq == 2 && r.action == "-NAK"),
                "sync @可错误 handler failure must auto-send -NAK; got {acks:?}"
            );
            assert!(
                acks.iter()
                    .any(|r| r.consumer == "c_async_ok" && r.seq == 3 && r.action == "+ACK"),
                "async Ok handler must auto-send +ACK; got {acks:?}"
            );
            assert!(
                acks.iter()
                    .any(|r| r.consumer == "c_async_fail" && r.seq == 4 && r.action == "-NAK"),
                "async @可错误 handler failure must auto-send -NAK; got {acks:?}"
            );
            assert!(
                RELEASED_TASK_COUNT.load(Ordering::SeqCst) >= released_before + 2,
                "async consumer tasks must be released via AsyncVTable::release_task"
            );

            // 7. Verify FREE_LIB_DATA shuts down all active background consumers cleanly
            assert_eq!(emq_on_notify(NotifyLib::FREE_LIB_DATA, 0, 0), notify_result::OK);
            (commands::COMMANDS[29].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.int_val }, 0);

            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
            assert!(cli_obj_slot.is_null());
        }

        consumer::clear_routes_for_test();
    }

    // ========================================================================
    // Test 6: Raw EDK ABI Async/Fallible Commands, JSON_DATA_TYPE & OBJECT_COPY Lifecycle
    // ========================================================================

    #[test]
    fn edk_abi_async_fallible_and_object_copy_lifecycle() {
        init_mock_host();
        let srv = MockNatsServer::start(None, None, None);

        let mut slot_a: *mut c_void = ptr::null_mut();
        let mut ptr_a: *mut c_void = (&mut slot_a as *mut *mut c_void) as *mut c_void;
        let mut arg_a = MDataInf::zeroed();
        arg_a.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
        arg_a.value.pp_compound_data = &mut ptr_a as *mut *mut c_void;

        let mut slot_b: *mut c_void = ptr::null_mut();
        let mut ptr_b: *mut c_void = (&mut slot_b as *mut *mut c_void) as *mut c_void;
        let mut arg_b = MDataInf::zeroed();
        arg_b.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
        arg_b.value.pp_compound_data = &mut ptr_b as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        unsafe {
            // 1. Ctor (0) + 异步连接 (4)
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut arg_a);
            let url_cs = CString::new(srv.url()).unwrap();
            let mut ac_args = [arg_a, make_text_arg(&url_cs), make_i32_arg(3000)];
            (commands::COMMANDS[4].func)(&mut ret, 3, ac_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(true));
            assert_eq!(snap.err_code, 0);

            // 2. OBJECT_COPY (2): shallow copy slot_b = slot_a then invoke copy
            slot_b = slot_a;
            let mut copy_args = [arg_b, arg_a];
            (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
            assert_eq!(slot_a, slot_b);

            // Destroy A; B remains connected and usable!
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_a);
            assert!(slot_a.is_null());
            (commands::COMMANDS[7].func)(&mut ret, 1, &mut arg_b);
            assert_eq!({ ret.value.bool_val }, 1);

            // 3. Create stream & consumer, 异步持久发布 (23) -> JSON_DATA_TYPE, 异步拉取消息 (26) -> 队列消息
            let sname = CString::new("ASYNC_S").unwrap();
            let subjs = CString::new(r#"["as.*"]"#).unwrap();
            let mut cs_args = [arg_b, make_text_arg(&sname), make_text_arg(&subjs)];
            (commands::COMMANDS[20].func)(&mut ret, 3, cs_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            let cname = CString::new("c1").unwrap();
            let mut cc_args = [arg_b, make_text_arg(&sname), make_text_arg(&cname)];
            (commands::COMMANDS[24].func)(&mut ret, 3, cc_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            let psubj = CString::new("as.item").unwrap();
            let pbody = CString::new(r#"{"k":"你好","n":7}"#).unwrap();
            let pid = CString::new("mid-77").unwrap();
            let mut ajp_args = [
                arg_b,
                make_text_arg(&psubj),
                make_text_arg(&pbody),
                make_text_arg(&pid),
            ];
            (commands::COMMANDS[23].func)(&mut ret, 4, ajp_args.as_mut_ptr());
            let jsnap = wait_task(ret.value.int64_val);
            assert_eq!(jsnap.err_code, 0);
            let ack = jsnap.json_val.expect("expected JSON_DATA_TYPE PubAck");
            assert_eq!(ack["stream"], "ASYNC_S");
            assert_eq!(ack["seq"], 1);
            assert_eq!(ack["duplicate"], false);

            // 异步拉取消息 (26) -> returns TYPE_QUEUE_MSG compound box!
            let mut apull_args = [
                arg_b,
                make_text_arg(&sname),
                make_text_arg(&cname),
                make_i32_arg(2000),
            ];
            (commands::COMMANDS[26].func)(&mut ret, 4, apull_args.as_mut_ptr());
            let msnap = wait_task(ret.value.int64_val);
            assert_eq!(msnap.err_code, 0);
            let (mdt, mbox_addr) = msnap.compound_ptr.expect("expected 队列消息 compound");
            assert_eq!(mdt, types::TYPE_QUEUE_MSG);
            assert_ne!(mbox_addr, 0);

            let mut msg_self = MDataInf::zeroed();
            msg_self.dt_data_type = types::TYPE_QUEUE_MSG;
            msg_self.value.compound_data = mbox_addr as *mut c_void;

            // Call 队列消息.是否有效(45), 取主题(38), 取序号(44), 取文本(40), 取JSON(42), 取消息头JSON(43), 确认(33)
            (commands::COMMANDS[45].func)(&mut ret, 1, &mut msg_self);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[38].func)(&mut ret, 1, &mut msg_self);
            assert_eq!(take_ret_text(&ret), "as.item");
            (commands::COMMANDS[44].func)(&mut ret, 1, &mut msg_self);
            assert_eq!({ ret.value.int64_val }, 1);
            (commands::COMMANDS[40].func)(&mut ret, 1, &mut msg_self);
            assert_eq!(take_ret_text(&ret), r#"{"k":"你好","n":7}"#);
            (commands::COMMANDS[42].func)(&mut ret, 1, &mut msg_self);
            let body_json = take_ret_json(&ret);
            assert_eq!(body_json["k"], "你好");
            assert_eq!(body_json["n"], 7);
            (commands::COMMANDS[43].func)(&mut ret, 1, &mut msg_self);
            let hdr_json = take_ret_json(&ret);
            assert_eq!(hdr_json["Nats-Msg-Id"], "mid-77");
            // Test 拒绝(30ms) via EDK ABI then re-pull and 确认(33)
            let mut nak_args = [msg_self, make_i64_arg(30)];
            (commands::COMMANDS[34].func)(&mut ret, 2, nak_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[31].func)(&mut ret, 1, &mut msg_self);
            edk::host::free(mbox_addr as *mut c_void);

            (commands::COMMANDS[26].func)(&mut ret, 4, apull_args.as_mut_ptr());
            let msnap2 = wait_task(ret.value.int64_val);
            assert_eq!(msnap2.err_code, 0);
            let (_, mbox_addr2) = msnap2.compound_ptr.expect("expected redelivered 队列消息");
            let mut msg_self2 = MDataInf::zeroed();
            msg_self2.dt_data_type = types::TYPE_QUEUE_MSG;
            msg_self2.value.compound_data = mbox_addr2 as *mut c_void;
            (commands::COMMANDS[33].func)(&mut ret, 1, &mut msg_self2);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[31].func)(&mut ret, 1, &mut msg_self2);
            edk::host::free(mbox_addr2 as *mut c_void);

            // 异步发布 (10) & 异步发布字节集 (12) + 异步请求 (14) success & 503 error paths
            let bsubj = CString::new("bin.async").unwrap();
            let (barg, braw) = make_bin_arg(&[1, 2, 3, 4]);
            let mut ab_args = [arg_b, make_text_arg(&bsubj), barg];
            (commands::COMMANDS[12].func)(&mut ret, 3, ab_args.as_mut_ptr());
            let bsnap = wait_task(ret.value.int64_val);
            assert_eq!(bsnap.bool_val, Some(true));
            assert_eq!(bsnap.err_code, 0);
            edk::host::free(braw as *mut c_void);

            // Responder on another client to verify 异步请求 (14) success path
            let resp_cli = Arc::new(client::MqClientInner::new());
            assert!(resp_cli.connect_sync(&srv.url(), Some(2000)));
            let rsid = resp_cli.subscribe_sync("rpc.async.hi", None);
            let resp_bg = Arc::clone(&resp_cli);
            let rthr = std::thread::spawn(move || {
                let req = resp_bg.next_sub_msg_sync(rsid, Some(2000));
                assert!(req.is_valid());
                assert!(req.reply_sync(&format!("ok:{}", req.text())));
            });
            let okreq_subj = CString::new("rpc.async.hi").unwrap();
            let okreq_body = CString::new("ping").unwrap();
            let mut ar_ok = [
                arg_b,
                make_text_arg(&okreq_subj),
                make_text_arg(&okreq_body),
                make_i32_arg(2000),
            ];
            (commands::COMMANDS[14].func)(&mut ret, 4, ar_ok.as_mut_ptr());
            let ok_snap = wait_task(ret.value.int64_val);
            assert_eq!(ok_snap.err_code, 0);
            assert_eq!(ok_snap.text_val.as_deref(), Some("ok:ping"));
            rthr.join().unwrap();
            resp_cli.close();

            let noreq_subj = CString::new("no.one.here").unwrap();
            let noreq_body = CString::new("hi").unwrap();
            let mut ar_args = [
                arg_b,
                make_text_arg(&noreq_subj),
                make_text_arg(&noreq_body),
                make_i32_arg(1000),
            ];
            (commands::COMMANDS[14].func)(&mut ret, 4, ar_args.as_mut_ptr());
            let rsnap = wait_task(ret.value.int64_val);
            assert_ne!(rsnap.err_code, 0);
            assert!(rsnap.err_msg.unwrap_or_default().contains("503"));

            // Destroy B
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_b);
            assert!(slot_b.is_null());
        }
    }
}
