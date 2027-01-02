use core::ffi::c_void;
use core::mem::size_of;
use core::slice;

use edk::abi::{
    AsyncVTable, Bool, ErrorInfoData, MDataInf, PfnBlockingFallibleThunk, PfnBlockingThunk,
    PfnCoroResume, PfnTaskCompleteCb, ASYNC_ABI_VERSION, SDT_INT64,
};

use super::{rt, StoredValue};
use crate::runtime::ffi_guard::{guard_or, guard_void};

pub unsafe extern "C" fn create_task() -> i64 {
    guard_or(0, || rt().create_task())
}
pub unsafe extern "C" fn retain_task(task_id: i64) {
    guard_void(|| rt().retain_task(task_id));
}
pub unsafe extern "C" fn release_task(task_id: i64) {
    guard_void(|| rt().release_task(task_id));
}
pub unsafe extern "C" fn cancel_task(task_id: i64) {
    guard_void(|| rt().cancel_task(task_id));
}
pub unsafe extern "C" fn is_done(task_id: i64) -> Bool {
    guard_or(0, || if rt().is_done(task_id) { 1 } else { 0 })
}
pub unsafe extern "C" fn complete_mdata(task_id: i64, val: *const MDataInf) {
    guard_void(|| {
        let v = StoredValue::from_mdata(val);
        rt().complete_value(task_id, v);
    });
}
pub unsafe extern "C" fn complete_text_utf8(task_id: i64, ptr_u8: *const u8, len: usize) {
    guard_void(|| {
        let bytes = if ptr_u8.is_null() || len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(ptr_u8, len).to_vec()
        };
        rt().complete_value(task_id, StoredValue::Text(bytes));
    });
}
pub unsafe extern "C" fn complete_bin(task_id: i64, ptr_u8: *const u8, len: usize) {
    guard_void(|| {
        let bytes = if ptr_u8.is_null() || len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(ptr_u8, len).to_vec()
        };
        rt().complete_value(task_id, StoredValue::Bin(bytes));
    });
}
pub unsafe extern "C" fn complete_i64(task_id: i64, val: i64) {
    guard_void(|| rt().complete_value(task_id, StoredValue::Scalar(SDT_INT64, val as u64)));
}
pub unsafe extern "C" fn try_poll_coro(
    awaited_task_id: i64,
    resume_fn: PfnCoroResume,
    coro_hdl: *mut c_void,
    out_val: *mut MDataInf,
) -> Bool {
    guard_or(0, || {
        if rt().try_poll_coro(awaited_task_id, resume_fn, coro_hdl, out_val) {
            1
        } else {
            0
        }
    })
}
pub unsafe extern "C" fn take_result(awaited_task_id: i64, out_val: *mut MDataInf) -> Bool {
    guard_or(0, || {
        if rt().take_result(awaited_task_id, out_val) {
            1
        } else {
            0
        }
    })
}
pub unsafe extern "C" fn block_on(task_id: i64, out_val: *mut MDataInf) -> Bool {
    guard_or(0, || {
        if rt().block_on(task_id, out_val) {
            1
        } else {
            0
        }
    })
}
pub unsafe extern "C" fn on_complete(
    task_id: i64,
    cb: PfnTaskCompleteCb,
    ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        if rt().on_complete(task_id, cb, ctx) {
            1
        } else {
            0
        }
    })
}
pub unsafe extern "C" fn spawn_coro(resume_fn: PfnCoroResume, coro_hdl: *mut c_void) {
    guard_void(|| rt().enqueue_coro(resume_fn, coro_hdl));
}
pub unsafe extern "C" fn spawn_blocking(run_fn: PfnBlockingThunk, env: *mut c_void) -> i64 {
    guard_or(0, || rt().spawn_blocking(run_fn, env))
}
pub unsafe extern "C" fn sleep_ms(ms: i32) -> i64 {
    guard_or(0, || rt().sleep_ms(ms))
}
pub unsafe extern "C" fn join_all(task_ids: *const i64, count: i32) -> i64 {
    guard_or(0, || {
        if task_ids.is_null() || count <= 0 {
            return rt().join_all(&[]);
        }
        let ids = slice::from_raw_parts(task_ids, count as usize);
        rt().join_all(ids)
    })
}
pub unsafe extern "C" fn complete_error(
    task_id: i64,
    code: i32,
    msg_ptr: *const u8,
    msg_len: usize,
    src_ptr: *const u8,
    src_len: usize,
) {
    guard_void(|| {
        let msg = if msg_ptr.is_null() || msg_len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(msg_ptr, msg_len).to_vec()
        };
        let src = if src_ptr.is_null() || src_len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(src_ptr, src_len).to_vec()
        };
        rt().complete_error(task_id, code, msg, src);
    });
}
pub unsafe extern "C" fn take_error(task_id: i64, out_err: *mut ErrorInfoData) -> Bool {
    guard_or(0, || if rt().take_error(task_id, out_err) { 1 } else { 0 })
}
pub unsafe extern "C" fn join_all_timeout(
    task_ids: *const i64,
    count: i32,
    timeout_ms: i32,
) -> i64 {
    guard_or(0, || {
        if task_ids.is_null() || count <= 0 {
            return rt().join_all_timeout(&[], timeout_ms);
        }
        let ids = slice::from_raw_parts(task_ids, count as usize);
        rt().join_all_timeout(ids, timeout_ms)
    })
}
pub unsafe extern "C" fn spawn_blocking_fallible(
    run_fn: PfnBlockingFallibleThunk,
    env: *mut c_void,
) -> i64 {
    guard_or(0, || rt().spawn_blocking_fallible(run_fn, env))
}
pub unsafe extern "C" fn complete_error_trace(
    task_id: i64,
    code: i32,
    msg_ptr: *const u8,
    msg_len: usize,
    src_ptr: *const u8,
    src_len: usize,
    trace_ptr: *const u8,
    trace_len: usize,
) {
    guard_void(|| {
        let msg = if msg_ptr.is_null() || msg_len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(msg_ptr, msg_len).to_vec()
        };
        let src = if src_ptr.is_null() || src_len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(src_ptr, src_len).to_vec()
        };
        let trace = if trace_ptr.is_null() || trace_len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(trace_ptr, trace_len).to_vec()
        };
        rt().complete_error_with_trace(task_id, code, msg, src, trace);
    });
}

static ASYNC_VTABLE: AsyncVTable = AsyncVTable {
    abi_version: ASYNC_ABI_VERSION,
    struct_size: size_of::<AsyncVTable>() as u32,
    create_task: create_task,
    retain_task: retain_task,
    release_task: release_task,
    cancel_task: cancel_task,
    is_done: is_done,
    complete_mdata: complete_mdata,
    complete_text_utf8: complete_text_utf8,
    complete_bin: complete_bin,
    complete_i64: complete_i64,
    try_poll_coro: try_poll_coro,
    take_result: take_result,
    block_on: block_on,
    on_complete: on_complete,
    spawn_coro: spawn_coro,
    spawn_blocking: spawn_blocking,
    sleep_ms: sleep_ms,
    join_all: join_all,
    complete_error: complete_error,
    take_error: take_error,
    join_all_timeout: join_all_timeout,
    spawn_blocking_fallible: spawn_blocking_fallible,
    complete_error_trace: complete_error_trace,
};

#[inline]
pub fn vtable() -> &'static AsyncVTable {
    &ASYNC_VTABLE
}
