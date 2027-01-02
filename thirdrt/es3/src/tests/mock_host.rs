//! 测试用宿主内存分配器、`AsyncVTable` 与 `JsonVTable` 桩实现。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::ffi::CString;
use std::sync::atomic::{AtomicI64, AtomicUsize, Ordering};
use std::sync::{Condvar, Mutex, OnceLock};
use std::time::{Duration, Instant};

use edk::abi::*;
use serde_json::Value;

// ========================================================================
// Mock Host Allocator + Mock AsyncVTable + Mock JsonVTable
// ========================================================================

static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

#[repr(C)]
struct MockJsonNode {
    header: JsonHandle,
    raw_json: String,
}

#[derive(Default)]
struct MockTask {
    done: bool,
    bool_val: Option<bool>,
    text_val: Option<String>,
    bin_val: Option<Vec<u8>>,
    json_val: Option<String>,
    i64_val: Option<i64>,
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

unsafe extern "C" fn mock_json_create_null() -> *mut JsonHandle {
    let node = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw_json: "null".to_string(),
    });
    Box::into_raw(node) as *mut JsonHandle
}

unsafe extern "C" fn mock_json_retain(h: *mut JsonHandle) -> *mut JsonHandle {
    if h.is_null() {
        return ptr::null_mut();
    }
    let orig = &*(h as *const MockJsonNode);
    let cloned = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw_json: orig.raw_json.clone(),
    });
    Box::into_raw(cloned) as *mut JsonHandle
}

unsafe extern "C" fn mock_json_release(h: *mut JsonHandle) {
    if !h.is_null() {
        drop(Box::from_raw(h as *mut MockJsonNode));
    }
}

unsafe extern "C" fn mock_json_deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
    mock_json_retain(h as *mut JsonHandle)
}

unsafe extern "C" fn mock_json_detach(h: *mut JsonHandle) -> *mut JsonHandle {
    h
}

unsafe extern "C" fn mock_json_kind(_h: *const JsonHandle) -> JsonKind {
    JsonKind::NULL
}

unsafe extern "C" fn mock_json_size(_h: *const JsonHandle) -> usize {
    0
}

unsafe extern "C" fn mock_json_equals(_a: *const JsonHandle, _b: *const JsonHandle) -> Bool {
    0
}

unsafe extern "C" fn mock_json_parse(
    slot: *mut *mut JsonHandle,
    utf8: *const c_char,
    len: usize,
    _err_cb: Option<PfnJsonSink>,
    _err_ctx: *mut c_void,
) -> Bool {
    if slot.is_null() || utf8.is_null() {
        return 0;
    }
    let slice = core::slice::from_raw_parts(utf8 as *const u8, len);
    let text = String::from_utf8_lossy(slice).into_owned();
    if serde_json::from_str::<Value>(&text).is_err() {
        return 0;
    }
    if !(*slot).is_null() {
        mock_json_release(*slot);
    }
    let node = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw_json: text,
    });
    *slot = Box::into_raw(node) as *mut JsonHandle;
    1
}

unsafe extern "C" fn mock_json_stringify(
    h: *const JsonHandle,
    _indent: i32,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    if h.is_null() {
        return 0;
    }
    let node = &*(h as *const MockJsonNode);
    if let Some(cb) = out_cb {
        cb(
            node.raw_json.as_ptr() as *const c_char,
            node.raw_json.len(),
            out_ctx,
        );
    }
    1
}

unsafe extern "C" fn mock_json_set_null(_s: *mut *mut JsonHandle) {}
unsafe extern "C" fn mock_json_set_bool(_s: *mut *mut JsonHandle, _v: Bool) {}
unsafe extern "C" fn mock_json_set_i64(_s: *mut *mut JsonHandle, _v: i64) {}
unsafe extern "C" fn mock_json_set_u64(_s: *mut *mut JsonHandle, _v: u64) {}
unsafe extern "C" fn mock_json_set_double(_s: *mut *mut JsonHandle, _v: f64) {}
unsafe extern "C" fn mock_json_set_string(
    _s: *mut *mut JsonHandle,
    _u: *const c_char,
    _l: usize,
) {
}
unsafe extern "C" fn mock_json_set_bytes(
    _s: *mut *mut JsonHandle,
    _d: *const Byte,
    _l: usize,
) {
}
unsafe extern "C" fn mock_json_get_bool(_h: *const JsonHandle, _o: *mut Bool) -> Bool {
    0
}
unsafe extern "C" fn mock_json_get_i64(_h: *const JsonHandle, _o: *mut i64) -> Bool {
    0
}
unsafe extern "C" fn mock_json_get_u64(_h: *const JsonHandle, _o: *mut u64) -> Bool {
    0
}
unsafe extern "C" fn mock_json_get_double(_h: *const JsonHandle, _o: *mut f64) -> Bool {
    0
}
unsafe extern "C" fn mock_json_get_sink(
    _h: *const JsonHandle,
    _cb: Option<PfnJsonSink>,
    _ctx: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_obj_has(
    _h: *const JsonHandle,
    _k: *const c_char,
    _l: usize,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_obj_get(
    _h: *const JsonHandle,
    _k: *const c_char,
    _l: usize,
) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn mock_json_obj_set(
    _s: *mut *mut JsonHandle,
    _k: *const c_char,
    _l: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_obj_remove(
    _s: *mut *mut JsonHandle,
    _k: *const c_char,
    _l: usize,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_obj_key_at(
    _h: *const JsonHandle,
    _i: usize,
    _cb: Option<PfnJsonSink>,
    _ctx: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_obj_val_at(
    _h: *const JsonHandle,
    _i: usize,
) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn mock_json_obj_merge(
    _s: *mut *mut JsonHandle,
    _src: *const JsonHandle,
    _ow: Bool,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_set(
    _s: *mut *mut JsonHandle,
    _i: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_push(
    _s: *mut *mut JsonHandle,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_remove(_s: *mut *mut JsonHandle, _i: usize) -> Bool {
    0
}

static MOCK_JSON_VTABLE: JsonVTable = JsonVTable {
    abi_version: JSON_ABI_VERSION,
    struct_size: size_of::<JsonVTable>() as u32,
    create_null: mock_json_create_null,
    retain: mock_json_retain,
    release: mock_json_release,
    deep_clone: mock_json_deep_clone,
    detach: mock_json_detach,
    kind: mock_json_kind,
    size: mock_json_size,
    equals: mock_json_equals,
    parse: mock_json_parse,
    stringify: mock_json_stringify,
    set_null: mock_json_set_null,
    set_bool: mock_json_set_bool,
    set_i64: mock_json_set_i64,
    set_u64: mock_json_set_u64,
    set_double: mock_json_set_double,
    set_string: mock_json_set_string,
    set_bytes: mock_json_set_bytes,
    set_empty_array: mock_json_set_null,
    set_empty_object: mock_json_set_null,
    get_bool: mock_json_get_bool,
    get_i64: mock_json_get_i64,
    get_u64: mock_json_get_u64,
    get_double: mock_json_get_double,
    get_string: mock_json_get_sink,
    get_bytes: mock_json_get_sink,
    obj_has: mock_json_obj_has,
    obj_get: mock_json_obj_get,
    obj_set: mock_json_obj_set,
    obj_remove: mock_json_obj_remove,
    obj_key_at: mock_json_obj_key_at,
    obj_val_at: mock_json_obj_val_at,
    obj_merge: mock_json_obj_merge,
    arr_get: mock_json_obj_val_at,
    arr_set: mock_json_arr_set,
    arr_push: mock_json_arr_push,
    arr_insert: mock_json_arr_set,
    arr_remove: mock_json_arr_remove,
    path_get: mock_json_obj_get,
    path_set: mock_json_obj_set,
    path_remove: mock_json_obj_remove,
};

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
    let json_str = if dt == JSON_DATA_TYPE && !slot.value.compound_data.is_null() {
        let jb = &*(slot.value.compound_data as *const JsonBox);
        if !jb.handle.is_null() {
            let node = &*(jb.handle as *const MockJsonNode);
            Some(node.raw_json.clone())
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
            t.json_val = json_str;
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

unsafe extern "C" fn mock_complete_bin(tid: i64, ptr_u8: *const u8, len: usize) {
    let data = if ptr_u8.is_null() || len == 0 {
        Vec::new()
    } else {
        core::slice::from_raw_parts(ptr_u8, len).to_vec()
    };
    finish_task(tid, |t| t.bin_val = Some(data));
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
        t.err_code = code;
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
unsafe extern "C" fn mock_take_error(_tid: i64, _out_err: *mut ErrorInfoData) -> Bool {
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

pub(super) fn init_mock_host() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
}

pub(super) struct TaskSnapshot {
    pub(super) bool_val: Option<bool>,
    pub(super) bin_val: Option<Vec<u8>>,
    pub(super) json_val: Option<String>,
    pub(super) err_code: i32,
    pub(super) err_msg: Option<String>,
}

pub(super) fn wait_task(tid: i64) -> TaskSnapshot {
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = tasks_map().lock().unwrap();
    let deadline = Instant::now() + Duration::from_secs(10);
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
        bin_val: t.bin_val.clone(),
        json_val: t.json_val.clone(),
        err_code: t.err_code,
        err_msg: t.err_msg.clone(),
    }
}

pub(super) fn make_text_arg(cs: &CString) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = cs.as_ptr() as *mut c_char;
    m
}

pub(super) fn make_bool_arg(v: bool) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_BOOL;
    m.value.bool_val = if v { 1 } else { 0 };
    m
}

pub(super) fn make_i32_arg(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

pub(super) fn make_null_arg() -> MDataInf {
    MDataInf::zeroed()
}

pub(super) fn make_bin_buf(data: &[u8]) -> Vec<u8> {
    let mut buf = Vec::with_capacity(8 + data.len());
    buf.extend_from_slice(&1i32.to_ne_bytes());
    buf.extend_from_slice(&(data.len() as i32).to_ne_bytes());
    buf.extend_from_slice(data);
    buf
}

pub(super) fn make_bin_arg(buf: &[u8]) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_BIN;
    m.value.bin_ptr = buf.as_ptr() as *mut u8;
    m
}

pub(super) fn take_ret_text(ret: &MDataInf) -> String {
    let p = unsafe { ret.value.text_ptr };
    if p.is_null() {
        return String::new();
    }
    let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
    edk::host::free(p as *mut c_void);
    s
}

pub(super) fn take_ret_bin(ret: &MDataInf) -> Vec<u8> {
    let p = unsafe { ret.value.bin_ptr };
    if p.is_null() {
        return Vec::new();
    }
    let len = unsafe { ptr::read_unaligned(p.add(4) as *const i32) };
    let data = if len <= 0 {
        Vec::new()
    } else {
        unsafe { core::slice::from_raw_parts(p.add(8), len as usize).to_vec() }
    };
    edk::host::free(p as *mut c_void);
    data
}

pub(super) fn take_ret_json(ret: &MDataInf) -> Value {
    assert_eq!({ ret.dt_data_type }, JSON_DATA_TYPE);
    let box_ptr = unsafe { ret.value.compound_data as *mut JsonBox };
    assert!(!box_ptr.is_null());
    let h = unsafe { (*box_ptr).handle };
    assert!(!h.is_null());
    let text = unsafe {
        let node = &*(h as *const MockJsonNode);
        node.raw_json.clone()
    };
    unsafe { mock_json_release(h) };
    edk::host::free(box_ptr as *mut c_void);
    serde_json::from_str(&text).expect("valid json in JsonBox")
}
