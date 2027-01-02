use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::sync::atomic::{AtomicI64, Ordering};
use std::sync::{Condvar, Mutex, OnceLock};

use edk::abi::*;

use crate::commands;

pub(super) static HOST_TEST_LOCK: Mutex<()> = Mutex::new(());
pub(super) static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

pub(super) struct MockTask {
    done: bool,
    pub(super) bool_val: Option<bool>,
    pub(super) i32_val: Option<i32>,
    pub(super) i64_val: Option<i64>,
    pub(super) text_val: Option<String>,
    pub(super) error: Option<(i32, String)>,
}

static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
pub(super) static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(1);

unsafe extern "C" fn mock_create_task() -> i64 {
    let tid = MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed);
    MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .insert(
            tid,
            MockTask {
                done: false,
                bool_val: None,
                i32_val: None,
                i64_val: None,
                text_val: None,
                error: None,
            },
        );
    tid
}

unsafe extern "C" fn mock_retain_task(_tid: i64) {}
unsafe extern "C" fn mock_release_task(tid: i64) {
    let _ = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .remove(&tid);
}
unsafe extern "C" fn mock_cancel_task(_tid: i64) {}
unsafe extern "C" fn mock_is_done(tid: i64) -> Bool {
    let map = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap();
    if map.get(&tid).map(|t| t.done).unwrap_or(false) {
        1
    } else {
        0
    }
}

fn finish_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
    {
        let mut map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        if let Some(t) = map.get_mut(&tid) {
            t.done = true;
            f(t);
        }
    }
    MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
}

unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
    if val.is_null() {
        finish_task(tid, |_| {});
        return;
    }
    let m = ptr::read_unaligned(val);
    finish_task(tid, |t| {
        if m.dt_data_type == SDT_BOOL {
            t.bool_val = Some(m.value.bool_val != 0);
        } else if m.dt_data_type == SDT_INT {
            t.i32_val = Some(m.value.int_val);
        } else if m.dt_data_type == SDT_INT64 {
            t.i64_val = Some(m.value.int64_val);
        }
    });
}

unsafe extern "C" fn mock_complete_text(tid: i64, utf8: *const u8, len: usize) {
    let s = if utf8.is_null() || len == 0 {
        String::new()
    } else {
        String::from_utf8_lossy(core::slice::from_raw_parts(utf8, len)).into_owned()
    };
    finish_task(tid, |t| t.text_val = Some(s));
}

unsafe extern "C" fn mock_complete_bin(_tid: i64, _d: *const u8, _l: usize) {}

unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
    finish_task(tid, |t| t.i64_val = Some(v));
}

unsafe extern "C" fn mock_try_poll_coro(
    _tid: i64,
    _r: PfnCoroResume,
    _h: *mut c_void,
    _o: *mut MDataInf,
) -> Bool {
    0
}
unsafe extern "C" fn mock_take_result(_tid: i64, _out: *mut MDataInf) -> Bool {
    0
}
unsafe extern "C" fn mock_block_on(_tid: i64, _o: *mut MDataInf) -> Bool {
    0
}
unsafe extern "C" fn mock_on_complete(
    _tid: i64,
    _cb: PfnTaskCompleteCb,
    _u: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn mock_spawn_coro(_r: PfnCoroResume, _h: *mut c_void) {}
unsafe extern "C" fn mock_spawn_blocking(_r: PfnBlockingThunk, _e: *mut c_void) -> i64 {
    0
}
unsafe extern "C" fn mock_sleep_ms(_ms: i32) -> i64 {
    0
}
unsafe extern "C" fn mock_join_all(_ids: *const i64, _n: i32) -> i64 {
    0
}
unsafe extern "C" fn mock_complete_error(
    tid: i64,
    code: i32,
    msg_ptr: *const u8,
    msg_len: usize,
    _src_ptr: *const u8,
    _src_len: usize,
) {
    let msg = if msg_ptr.is_null() || msg_len == 0 {
        String::new()
    } else {
        String::from_utf8_lossy(core::slice::from_raw_parts(msg_ptr, msg_len)).into_owned()
    };
    finish_task(tid, |t| t.error = Some((code, msg)));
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

// Minimal mock JsonVTable storing raw JSON string in Box<String>
unsafe extern "C" fn mock_json_create_null() -> *mut JsonHandle {
    Box::into_raw(Box::new("null".to_string())) as *mut JsonHandle
}
unsafe extern "C" fn mock_json_retain(h: *mut JsonHandle) -> *mut JsonHandle {
    h
}
unsafe extern "C" fn mock_json_release(h: *mut JsonHandle) {
    if !h.is_null() {
        drop(Box::from_raw(h as *mut String));
    }
}
unsafe extern "C" fn mock_json_deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
    if h.is_null() {
        return mock_json_create_null();
    }
    let s = &*(h as *const String);
    Box::into_raw(Box::new(s.clone())) as *mut JsonHandle
}
unsafe extern "C" fn mock_json_detach(h: *mut JsonHandle) -> *mut JsonHandle {
    h
}
unsafe extern "C" fn mock_json_kind(_h: *const JsonHandle) -> JsonKind {
    JsonKind(0)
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
    if slot.is_null() {
        return 0;
    }
    let s = if utf8.is_null() || len == 0 {
        "null".to_string()
    } else {
        String::from_utf8_lossy(core::slice::from_raw_parts(utf8 as *const u8, len)).into_owned()
    };
    if serde_json::from_str::<serde_json::Value>(&s).is_err() {
        return 0;
    }
    let old = ptr::read_unaligned(slot);
    if !old.is_null() {
        mock_json_release(old);
    }
    ptr::write_unaligned(slot, Box::into_raw(Box::new(s)) as *mut JsonHandle);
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
    let s = &*(h as *const String);
    if let Some(cb) = out_cb {
        cb(s.as_ptr() as *const c_char, s.len(), out_ctx);
    }
    1
}
unsafe extern "C" fn mock_json_set_null(_slot: *mut *mut JsonHandle) {}
unsafe extern "C" fn mock_json_set_bool(_slot: *mut *mut JsonHandle, _v: Bool) {}
unsafe extern "C" fn mock_json_set_i64(_slot: *mut *mut JsonHandle, _v: i64) {}
unsafe extern "C" fn mock_json_set_u64(_slot: *mut *mut JsonHandle, _v: u64) {}
unsafe extern "C" fn mock_json_set_double(_slot: *mut *mut JsonHandle, _v: f64) {}
unsafe extern "C" fn mock_json_set_string(
    _slot: *mut *mut JsonHandle,
    _u: *const c_char,
    _l: usize,
) {
}
unsafe extern "C" fn mock_json_set_bytes(_slot: *mut *mut JsonHandle, _d: *const Byte, _l: usize) {}
unsafe extern "C" fn mock_json_set_empty_array(_slot: *mut *mut JsonHandle) {}
unsafe extern "C" fn mock_json_set_empty_object(_slot: *mut *mut JsonHandle) {}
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
unsafe extern "C" fn mock_json_get_string(
    _h: *const JsonHandle,
    _c: Option<PfnJsonSink>,
    _u: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_get_bytes(
    _h: *const JsonHandle,
    _c: Option<PfnJsonSink>,
    _u: *mut c_void,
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
    _c: Option<PfnJsonSink>,
    _u: *mut c_void,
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
    _o: Bool,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_get(_h: *const JsonHandle, _i: usize) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn mock_json_arr_set(
    _s: *mut *mut JsonHandle,
    _i: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_push(_s: *mut *mut JsonHandle, _v: *const JsonHandle) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_insert(
    _s: *mut *mut JsonHandle,
    _i: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_arr_remove(_s: *mut *mut JsonHandle, _i: usize) -> Bool {
    0
}
unsafe extern "C" fn mock_json_path_get(
    _h: *const JsonHandle,
    _p: *const c_char,
    _l: usize,
) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn mock_json_path_set(
    _s: *mut *mut JsonHandle,
    _p: *const c_char,
    _l: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn mock_json_path_remove(
    _s: *mut *mut JsonHandle,
    _p: *const c_char,
    _l: usize,
) -> Bool {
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
    set_empty_array: mock_json_set_empty_array,
    set_empty_object: mock_json_set_empty_object,
    get_bool: mock_json_get_bool,
    get_i64: mock_json_get_i64,
    get_u64: mock_json_get_u64,
    get_double: mock_json_get_double,
    get_string: mock_json_get_string,
    get_bytes: mock_json_get_bytes,
    obj_has: mock_json_obj_has,
    obj_get: mock_json_obj_get,
    obj_set: mock_json_obj_set,
    obj_remove: mock_json_obj_remove,
    obj_key_at: mock_json_obj_key_at,
    obj_val_at: mock_json_obj_val_at,
    obj_merge: mock_json_obj_merge,
    arr_get: mock_json_arr_get,
    arr_set: mock_json_arr_set,
    arr_push: mock_json_arr_push,
    arr_insert: mock_json_arr_insert,
    arr_remove: mock_json_arr_remove,
    path_get: mock_json_path_get,
    path_set: mock_json_path_set,
    path_remove: mock_json_path_remove,
};

pub(super) unsafe extern "system" fn mock_notify_sys(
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

pub(super) fn wait_task(tid: i64) -> MockTask {
    let map = MOCK_TASKS.get().expect("mock tasks initialized");
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = map.lock().unwrap();
    while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
        g = cond.wait(g).unwrap();
    }
    g.remove(&tid).expect("task exists")
}

pub(super) fn mk_text_arg(s: &std::ffi::CString) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = s.as_ptr() as *mut c_char;
    m
}

pub(super) fn mk_i32_arg(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

pub(super) fn mk_ptr_arg(ptr: usize) -> MDataInf {
    let mut m = MDataInf::zeroed();
    #[cfg(target_pointer_width = "64")]
    {
        m.dt_data_type = SDT_UINT64;
        m.value.uint64_val = ptr as u64;
    }
    #[cfg(target_pointer_width = "32")]
    {
        m.dt_data_type = SDT_UINT32;
        m.value.uint_val = ptr as u32;
    }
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

pub(super) fn take_ret_json(ret: &MDataInf) -> String {
    assert_eq!({ ret.dt_data_type }, JSON_DATA_TYPE);
    let box_ptr = unsafe { ret.value.compound_data } as *mut *mut JsonHandle;
    if box_ptr.is_null() {
        return String::new();
    }
    let h = unsafe { ptr::read_unaligned(box_ptr) };
    let s = if h.is_null() {
        String::new()
    } else {
        let owned = unsafe { &*(h as *const String) }.clone();
        unsafe { mock_json_release(h) };
        owned
    };
    edk::host::free(box_ptr as *mut c_void);
    s
}

pub(super) fn free_ret_qb_chain(ret: &MDataInf) {
    assert_eq!({ ret.dt_data_type }, local_type(2));
    let box_ptr = unsafe { ret.value.compound_data };
    if !box_ptr.is_null() {
        let mut tmp = MDataInf::zeroed();
        tmp.dt_data_type = local_type(2);
        tmp.value.compound_data = box_ptr;
        let mut dummy = MDataInf::zeroed();
        unsafe {
            (commands::COMMANDS[42].func)(&mut dummy, 1, &mut tmp);
        }
        edk::host::free(box_ptr);
    }
}
