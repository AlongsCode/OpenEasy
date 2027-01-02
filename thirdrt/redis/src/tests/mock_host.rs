//! Shared mock host allocator and mock AsyncVTable harness for Redis unit tests.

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

static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

#[derive(Default)]
pub(super) struct MockTask {
    done: bool,
    bool_val: Option<bool>,
    text_val: Option<String>,
    i64_val: Option<i64>,
    err_code: i32,
    err_msg: Option<String>,
    released: bool,
    cbs: Vec<(PfnTaskCompleteCb, usize)>,
}

static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(1000);
pub(super) static RELEASED_TASK_COUNT: AtomicUsize = AtomicUsize::new(0);

fn tasks_map() -> &'static Mutex<HashMap<i64, MockTask>> {
    MOCK_TASKS.get_or_init(|| Mutex::new(HashMap::new()))
}

pub(super) unsafe extern "C" fn mock_create_task() -> i64 {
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

pub(super) fn finish_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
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
    finish_task(tid, |t| {
        if dt == SDT_BOOL {
            t.bool_val = Some(slot.value.bool_val != 0);
        } else if dt == SDT_INT64 {
            t.i64_val = Some(slot.value.int64_val);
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

pub(super) fn wait_task(tid: i64) -> (Option<bool>, Option<String>, Option<i64>, i32, Option<String>) {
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
    (t.bool_val, t.text_val.clone(), t.i64_val, t.err_code, t.err_msg.clone())
}

pub(super) fn make_text_arg(cs: &CString) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = cs.as_ptr() as *mut c_char;
    m
}

pub(super) fn make_i32_arg(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

pub(super) fn make_i64_arg(v: i64) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT64;
    m.value.int64_val = v;
    m
}

pub(super) fn make_ptr_arg(addr: usize) -> MDataInf {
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

pub(super) fn take_ret_text(ret: &MDataInf) -> String {
    let p = unsafe { ret.value.text_ptr };
    if p.is_null() {
        return String::new();
    }
    let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
    edk::host::free(p as *mut c_void);
    s
}

