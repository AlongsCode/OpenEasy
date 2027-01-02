//! 测试共享 Mock 宿主环境（`NotifySys` 内存分配器与 `AsyncVTable` 任务调度桩）。

use core::ffi::c_void;
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::sync::atomic::{AtomicI64, Ordering};
use std::sync::{Arc, Condvar, Mutex, OnceLock};

use edk::abi::*;

static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

struct MockTask {
    done: bool,
    text: Option<String>,
    bin: Option<Vec<u8>>,
    i64_val: Option<i64>,
    raw_ptr: Option<usize>,
    err: Option<(i32, String)>,
    cbs: Vec<(PfnTaskCompleteCb, usize)>,
}

static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(100);

pub(super) unsafe extern "C" fn mock_create_task() -> i64 {
    let tid = MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed);
    MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .insert(
            tid,
            MockTask {
                done: false,
                text: None,
                bin: None,
                i64_val: None,
                raw_ptr: None,
                err: None,
                cbs: Vec::new(),
            },
        );
    tid
}

unsafe extern "C" fn mock_retain_task(_tid: i64) {}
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

unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
    let p = if val.is_null() {
        0usize
    } else {
        (*val).value.compound_data as usize
    };
    finish_mock_task(tid, |t| t.raw_ptr = Some(p));
}

fn finish_mock_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
    let cbs = {
        let mut map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        if let Some(t) = map.get_mut(&tid) {
            t.done = true;
            f(t);
            core::mem::take(&mut t.cbs)
        } else {
            Vec::new()
        }
    };
    MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
    for (cb, u) in cbs {
        unsafe { cb(tid, u as *mut c_void) };
    }
}

pub(super) unsafe extern "C" fn mock_complete_text(tid: i64, utf8: *const u8, len: usize) {
    let s = if utf8.is_null() {
        String::new()
    } else {
        let slice = core::slice::from_raw_parts(utf8, len);
        String::from_utf8_lossy(slice).into_owned()
    };
    finish_mock_task(tid, |t| t.text = Some(s));
}

unsafe extern "C" fn mock_complete_bin(tid: i64, d: *const u8, l: usize) {
    let v = if d.is_null() || l == 0 {
        Vec::new()
    } else {
        core::slice::from_raw_parts(d, l).to_vec()
    };
    finish_mock_task(tid, |t| t.bin = Some(v));
}

unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
    finish_mock_task(tid, |t| t.i64_val = Some(v));
}

unsafe extern "C" fn mock_try_poll_coro(
    _tid: i64,
    _r: PfnCoroResume,
    _h: *mut c_void,
    _o: *mut MDataInf,
) -> Bool {
    0
}

unsafe extern "C" fn mock_take_result(tid: i64, out: *mut MDataInf) -> Bool {
    let map = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap();
    let Some(t) = map.get(&tid) else {
        return 0;
    };
    if !t.done {
        return 0;
    }
    if !out.is_null() {
        if let Some(s) = &t.text {
            (*out).dt_data_type = SDT_TEXT;
            (*out).value.text_ptr = edk::host::clone_text(s);
        } else if let Some(b) = &t.bin {
            (*out).dt_data_type = SDT_BIN;
            (*out).value.bin_ptr = edk::host::clone_bin(b);
        } else if let Some(n) = t.i64_val {
            (*out).dt_data_type = SDT_INT64;
            (*out).value.int64_val = n;
        }
    }
    1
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
unsafe extern "C" fn mock_join_all(_ids: *const i64, _n: i32) -> i64 {
    0
}

unsafe extern "C" fn mock_on_complete(
    tid: i64,
    cb: PfnTaskCompleteCb,
    user: *mut c_void,
) -> Bool {
    let mut map = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap();
    let Some(t) = map.get_mut(&tid) else {
        return 1;
    };
    if t.done {
        1
    } else {
        t.cbs.push((cb, user as usize));
        0
    }
}

unsafe extern "C" fn mock_release_task(tid: i64) {
    let _ = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap()
        .remove(&tid);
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
    finish_mock_task(tid, |t| t.err = Some((code, msg)));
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

unsafe extern "C" fn mock_take_error(tid: i64, out_err: *mut edk::abi::ErrorInfoData) -> Bool {
    let map = MOCK_TASKS
        .get_or_init(|| Mutex::new(HashMap::new()))
        .lock()
        .unwrap();
    let Some(t) = map.get(&tid) else {
        return 0;
    };
    let Some((code, msg)) = &t.err else {
        return 0;
    };
    if !out_err.is_null() {
        (*out_err).code = *code;
        (*out_err).msg = edk::host::clone_text(msg);
        (*out_err).source = core::ptr::null_mut();
        (*out_err).trace = core::ptr::null_mut();
    }
    1
}

unsafe extern "C" fn mock_join_all_timeout(_ids: *const i64, _c: i32, _t: i32) -> i64 {
    0
}

unsafe extern "C" fn mock_spawn_blocking_fallible(
    _f: edk::abi::PfnBlockingFallibleThunk,
    _e: *mut c_void,
) -> i64 {
    0
}

static MOCK_ASYNC_VTABLE: AsyncVTable = AsyncVTable {
    abi_version: ASYNC_ABI_VERSION,
    struct_size: core::mem::size_of::<AsyncVTable>() as u32,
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

pub(super) unsafe extern "system" fn mock_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    _p2: NotifyParam,
) -> NotifyRet {
    if msg == NotifySys::NAS_GET_ASYNC_VTABLE {
        return notify_ptr(&MOCK_ASYNC_VTABLE);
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

pub(super) fn wait_mock_task_text(tid: i64) -> String {
    let map = MOCK_TASKS.get().unwrap();
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = map.lock().unwrap();
    while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
        g = cond.wait(g).unwrap();
    }
    g.get(&tid).and_then(|t| t.text.clone()).unwrap_or_default()
}

pub(super) fn wait_mock_task_bin_or_err(tid: i64) -> Result<Vec<u8>, (i32, String)> {
    let map = MOCK_TASKS.get().unwrap();
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = map.lock().unwrap();
    while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
        g = cond.wait(g).unwrap();
    }
    let Some(t) = g.get(&tid) else {
        return Err((-1, "missing task".to_string()));
    };
    if let Some((code, msg)) = &t.err {
        return Err((*code, msg.clone()));
    }
    Ok(t.bin.clone().unwrap_or_default())
}

pub(super) fn wait_mock_task_i64(tid: i64) -> i64 {
    let map = MOCK_TASKS.get().unwrap();
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = map.lock().unwrap();
    while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
        g = cond.wait(g).unwrap();
    }
    g.get(&tid).and_then(|t| t.i64_val).unwrap_or(0)
}

pub(super) fn wait_mock_task_arc_or_err<T>(tid: i64) -> Result<Arc<T>, (i32, String)> {
    let map = MOCK_TASKS.get().unwrap();
    let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
    let mut g = map.lock().unwrap();
    while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
        g = cond.wait(g).unwrap();
    }
    let Some(t) = g.get(&tid) else {
        return Err((-1, "missing task".to_string()));
    };
    if let Some((code, msg)) = &t.err {
        return Err((*code, msg.clone()));
    }
    let box_addr = t.raw_ptr.unwrap_or(0);
    assert!(box_addr != 0, "expected non-null compound box pointer");
    unsafe {
        let box_ptr = box_addr as *mut *mut c_void;
        let raw_arc = core::ptr::read_unaligned(box_ptr) as *const T;
        edk::host::free(box_ptr as *mut c_void);
        Ok(Arc::from_raw(raw_arc))
    }
}
