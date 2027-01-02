//! Zero-dependency cross-platform stackless async coroutine runtime for `ert`.
//! Bridges LLVM `presplitcoroutine` (`@异步 = 真` subprograms compiled by `easycl`),
//! built-in async primitives (`异步`, `等待`, `异步延时`, `等待全部`), and external Tokio-based
//! support libraries (such as `互联网扩展支持库 enet`) via `NotifyLib/NotifySys::NAS_GET_ASYNC_VTABLE (1045)`.
//! Components:

mod abi_impl;
mod executor;
#[cfg(test)]
mod tests;

pub use abi_impl::vtable;
use executor::rt;

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr::{self, NonNull};
use core::slice;

use edk::abi::{
    DataType, ErrorInfoData, JsonBox, JsonHandle, MDataInf, PfnBlockingFallibleThunk,
    PfnBlockingThunk, PfnCoroResume, DT_IS_VAR, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE,
    SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR,
    SDT_SHORT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::runtime::{core_app, json, value};

// 1. Owned Cross-Thread Value Storage (Safe across Coroutine Suspends)

/// Reference-counted RAII handle to a live `json::JsonNode`.
///
/// The raw pointer is private and only constructible via `unsafe` constructors so
/// safe Rust cannot forge invalid pointers. `Clone` and `Drop` balance the node's
/// intrusive atomic refcount via `json::add_ref` / `json::dec_ref`.
#[repr(transparent)]
pub struct RetainedJson(NonNull<json::JsonNode>);

// SAFETY: `JsonNode` uses an atomic `AtomicU32` refcount with Acquire/AcqRel
// synchronization and copy-on-write detaching (`detach_slot` / `detach_ptr`)
// before any mutation when shared (`refcount > 1`). Sharing or moving a
// `RetainedJson` across threads only performs atomic refcount operations and
// read-only pointer access.
unsafe impl Send for RetainedJson {}
unsafe impl Sync for RetainedJson {}

impl RetainedJson {
    /// Retains `ptr` (incrementing its refcount) if non-null.
    ///
    /// # Safety
    /// `ptr` must be null or point to a live `json::JsonNode` managed by `runtime::json`.
    #[inline]
    pub unsafe fn retain(ptr: *mut json::JsonNode) -> Option<Self> {
        NonNull::new(ptr).map(|nn| {
            json::add_ref(nn.as_ptr());
            Self(nn)
        })
    }

    /// Takes ownership of an already-retained `JsonNode` pointer without adding a reference.
    ///
    /// # Safety
    /// `ptr` must be null or point to a live `json::JsonNode` with one owned reference
    /// transferred to this handle.
    #[inline]
    pub unsafe fn from_raw(ptr: *mut json::JsonNode) -> Option<Self> {
        NonNull::new(ptr).map(Self)
    }

    #[inline]
    pub fn as_ptr(&self) -> *mut json::JsonNode {
        self.0.as_ptr()
    }
}

impl Clone for RetainedJson {
    #[inline]
    fn clone(&self) -> Self {
        json::add_ref(self.0.as_ptr());
        Self(self.0)
    }
}

impl Drop for RetainedJson {
    #[inline]
    fn drop(&mut self) {
        json::dec_ref(self.0.as_ptr());
    }
}

impl core::fmt::Debug for RetainedJson {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.debug_tuple("RetainedJson").field(&self.0).finish()
    }
}

#[derive(Clone)]
pub enum StoredValue {
    Null,
    Scalar(DataType, u64),
    Text(Vec<u8>),
    Bin(Vec<u8>),
    Json(Option<RetainedJson>),
    RawPtr(DataType, usize),
}

pub(self) fn clone_text_to_krnl(bytes: &[u8]) -> *mut c_char {
    let clean = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    let p = core_app::krnl_malloc((clean + 1) as u32) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        if clean > 0 {
            ptr::copy_nonoverlapping(bytes.as_ptr(), p, clean);
        }
        *p.add(clean) = 0;
    }
    p as *mut c_char
}

fn clone_bin_to_krnl(data: &[u8]) -> *mut u8 {
    let p = core_app::krnl_malloc((8 + data.len()) as u32) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    unsafe {
        *(p as *mut i32) = 1;
        *(p.add(4) as *mut i32) = data.len() as i32;
        if !data.is_empty() {
            ptr::copy_nonoverlapping(data.as_ptr(), p.add(8), data.len());
        }
    }
    p
}

impl StoredValue {
    pub unsafe fn from_mdata(src: *const MDataInf) -> Self {
        if src.is_null() {
            return StoredValue::Null;
        }
        let slot = value::copy_slot(&*src);
        let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
        let base = slot.dt_data_type & !DT_IS_VAR;
        match base {
            SDT_NULL => StoredValue::Null,
            SDT_BYTE => {
                let v = if is_var && !slot.value.p_byte.is_null() {
                    *slot.value.p_byte
                } else {
                    slot.value.byte_val
                };
                StoredValue::Scalar(SDT_BYTE, v as u64)
            }
            SDT_SHORT => {
                let v = if is_var && !slot.value.p_short.is_null() {
                    *slot.value.p_short
                } else {
                    slot.value.short_val
                };
                StoredValue::Scalar(SDT_SHORT, v as u16 as u64)
            }
            SDT_UINT16 => {
                let v = if is_var && !slot.value.p_uint16.is_null() {
                    *slot.value.p_uint16
                } else {
                    slot.value.uint16_val
                };
                StoredValue::Scalar(SDT_UINT16, v as u64)
            }
            SDT_INT | SDT_BOOL | SDT_UINT32 => {
                let v = if is_var && !slot.value.p_int.is_null() {
                    *slot.value.p_int
                } else {
                    slot.value.int_val
                };
                StoredValue::Scalar(base, v as u32 as u64)
            }
            SDT_INT64 | SDT_UINT64 => {
                let v = if is_var && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                };
                StoredValue::Scalar(base, v as u64)
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                let v = if is_var && !slot.value.p_uintptr.is_null() {
                    *slot.value.p_uintptr
                } else {
                    slot.value.uintptr_val
                };
                StoredValue::Scalar(base, v as u64)
            }
            SDT_FLOAT => {
                let v = if is_var && !slot.value.p_float.is_null() {
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                };
                StoredValue::Scalar(SDT_FLOAT, v.to_bits() as u64)
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var && !slot.value.p_double.is_null() {
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                };
                StoredValue::Scalar(base, v.to_bits())
            }
            SDT_TEXT => {
                let p = if is_var {
                    if slot.value.pp_text.is_null() {
                        ptr::null()
                    } else {
                        *slot.value.pp_text as *const c_char
                    }
                } else {
                    slot.value.text_ptr as *const c_char
                };
                if p.is_null() {
                    StoredValue::Text(Vec::new())
                } else {
                    StoredValue::Text(CStr::from_ptr(p).to_bytes().to_vec())
                }
            }
            SDT_BIN => {
                let p = if is_var {
                    if slot.value.pp_bin.is_null() {
                        ptr::null()
                    } else {
                        *slot.value.pp_bin as *const u8
                    }
                } else {
                    slot.value.bin_ptr as *const u8
                };
                if p.is_null() {
                    StoredValue::Bin(Vec::new())
                } else {
                    let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
                    if len <= 0 {
                        StoredValue::Bin(Vec::new())
                    } else {
                        StoredValue::Bin(slice::from_raw_parts(p.add(8), len as usize).to_vec())
                    }
                }
            }
            JSON_DATA_TYPE => {
                let box_ptr = if is_var && !slot.value.pp_compound_data.is_null() {
                    *slot.value.pp_compound_data
                } else {
                    slot.value.compound_data
                };
                if box_ptr.is_null() {
                    StoredValue::Json(None)
                } else {
                    let h = *(box_ptr as *const *mut JsonHandle);
                    let node = json::as_node(h);
                    StoredValue::Json(RetainedJson::retain(node))
                }
            }
            other => {
                let p = if is_var && !slot.value.pp_compound_data.is_null() {
                    *slot.value.pp_compound_data
                } else {
                    slot.value.compound_data
                };
                StoredValue::RawPtr(other, p as usize)
            }
        }
    }

    pub unsafe fn write_to_mdata(&self, dst: *mut MDataInf) {
        if dst.is_null() {
            return;
        }
        let mut out = MDataInf::zeroed();
        match self {
            StoredValue::Null => {}
            StoredValue::Scalar(dt, bits) => {
                out.dt_data_type = *dt;
                match *dt {
                    SDT_BYTE => out.value.byte_val = *bits as u8,
                    SDT_SHORT => out.value.short_val = *bits as u16 as i16,
                    SDT_UINT16 => out.value.uint16_val = *bits as u16,
                    SDT_INT | SDT_BOOL | SDT_UINT32 => out.value.int_val = *bits as u32 as i32,
                    SDT_INT64 | SDT_UINT64 => out.value.int64_val = *bits as i64,
                    SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => out.value.uintptr_val = *bits as usize,
                    SDT_FLOAT => out.value.float_val = f32::from_bits(*bits as u32),
                    SDT_DOUBLE | SDT_DATE_TIME => out.value.double_val = f64::from_bits(*bits),
                    _ => out.value.int64_val = *bits as i64,
                }
            }
            StoredValue::Text(bytes) => {
                out.dt_data_type = SDT_TEXT;
                out.value.text_ptr = clone_text_to_krnl(bytes);
            }
            StoredValue::Bin(data) => {
                out.dt_data_type = SDT_BIN;
                out.value.bin_ptr = clone_bin_to_krnl(data);
            }
            StoredValue::Json(retained) => {
                out.dt_data_type = JSON_DATA_TYPE;
                let jb = core_app::krnl_malloc(size_of::<JsonBox>() as u32) as *mut JsonBox;
                if !jb.is_null() {
                    let node = match retained {
                        Some(r) => {
                            let p = r.as_ptr();
                            json::add_ref(p);
                            p
                        }
                        None => ptr::null_mut(),
                    };
                    (*jb).handle = node as *mut JsonHandle;
                }
                out.value.compound_data = jb as *mut c_void;
            }
            StoredValue::RawPtr(dt, addr) => {
                out.dt_data_type = *dt;
                out.value.compound_data = *addr as *mut c_void;
            }
        }
        ptr::write_unaligned(dst, out);
    }
}

pub(self) unsafe fn free_owned_mdata(slot: &MDataInf) {
    let base = slot.dt_data_type & !DT_IS_VAR;
    if (slot.dt_data_type & DT_IS_VAR) != 0 {
        return;
    }
    match base {
        SDT_TEXT => {
            if !slot.value.text_ptr.is_null() {
                core_app::krnl_free(slot.value.text_ptr as *mut c_void);
            }
        }
        SDT_BIN => {
            if !slot.value.bin_ptr.is_null() {
                core_app::krnl_free(slot.value.bin_ptr as *mut c_void);
            }
        }
        JSON_DATA_TYPE => {
            let box_ptr = slot.value.compound_data as *mut JsonBox;
            if !box_ptr.is_null() {
                let node = json::as_node((*box_ptr).handle);
                if !node.is_null() {
                    json::dec_ref(node);
                }
                core_app::krnl_free(box_ptr as *mut c_void);
            }
        }
        _ => {}
    }
}

// 3. Public Rust Helpers & C-ABI AsyncVTable (NotifyLib/Sys 1045)

pub fn create_task() -> i64 {
    rt().create_task()
}

pub fn complete_mdata(task_id: i64, val: *const MDataInf) {
    let stored = unsafe { StoredValue::from_mdata(val) };
    rt().complete_value(task_id, stored);
}

pub fn try_poll_coro(
    awaited_id: i64,
    resume_fn: PfnCoroResume,
    coro_hdl: *mut c_void,
    out_val: *mut MDataInf,
) -> bool {
    rt().try_poll_coro(awaited_id, resume_fn, coro_hdl, out_val)
}

pub fn take_result(awaited_id: i64, out_val: *mut MDataInf) -> bool {
    rt().take_result(awaited_id, out_val)
}

pub fn block_on(task_id: i64, out_val: *mut MDataInf) -> bool {
    rt().block_on(task_id, out_val)
}

pub fn spawn_coro(resume_fn: PfnCoroResume, coro_hdl: *mut c_void) {
    rt().enqueue_coro(resume_fn, coro_hdl);
}

pub fn spawn_coro_for_task(task_id: i64, resume_fn: PfnCoroResume, coro_hdl: *mut c_void) {
    rt().enqueue_coro_with_task(Some(task_id), resume_fn, coro_hdl);
}

pub fn spawn_blocking(run_fn: PfnBlockingThunk, env: *mut c_void) -> i64 {
    rt().spawn_blocking(run_fn, env)
}

pub fn spawn_blocking_fallible(run_fn: PfnBlockingFallibleThunk, env: *mut c_void) -> i64 {
    rt().spawn_blocking_fallible(run_fn, env)
}

pub fn sleep_ms(ms: i32) -> i64 {
    rt().sleep_ms(ms)
}

pub fn join_all(ids: &[i64]) -> i64 {
    rt().join_all(ids)
}

pub fn join_all_timeout(ids: &[i64], timeout_ms: i32) -> i64 {
    rt().join_all_timeout(ids, timeout_ms)
}

pub fn complete_error(task_id: i64, code: i32, msg: Vec<u8>, source: Vec<u8>) {
    rt().complete_error(task_id, code, msg, source)
}

pub fn complete_error_with_trace(
    task_id: i64,
    code: i32,
    msg: Vec<u8>,
    source: Vec<u8>,
    trace: Vec<u8>,
) {
    rt().complete_error_with_trace(task_id, code, msg, source, trace)
}

pub fn take_error(task_id: i64, out_err: *mut ErrorInfoData) -> bool {
    rt().take_error(task_id, out_err)
}

/// 在可恢复错误向外传播时，将当前调用帧前插到 `ErrorInfoData::trace`（`外层 -> 内层`）。
pub fn prepend_error_frame(err_ptr: *mut ErrorInfoData, frame: &[u8]) {
    if err_ptr.is_null() || frame.is_empty() {
        return;
    }
    unsafe {
        let mut data = ptr::read_unaligned(err_ptr);
        let cur_trace: &[u8] = if !data.trace.is_null() {
            CStr::from_ptr(data.trace).to_bytes()
        } else if !data.source.is_null() {
            CStr::from_ptr(data.source).to_bytes()
        } else {
            &[]
        };
        let sep: &[u8] = b" -> ";
        // 避免同一帧重复拼接（例如源函数自己 return error 后无需写成 A -> A）
        let already_prefixed = cur_trace == frame
            || (cur_trace.len() > frame.len() + sep.len()
                && cur_trace.starts_with(frame)
                && &cur_trace[frame.len()..frame.len() + sep.len()] == sep);
        let new_bytes = if cur_trace.is_empty() {
            frame.to_vec()
        } else if already_prefixed {
            if !data.trace.is_null() {
                return;
            }
            cur_trace.to_vec()
        } else {
            let mut v = Vec::with_capacity(frame.len() + sep.len() + cur_trace.len());
            v.extend_from_slice(frame);
            v.extend_from_slice(sep);
            v.extend_from_slice(cur_trace);
            v
        };
        let old_trace = data.trace;
        data.trace = clone_text_to_krnl(&new_bytes);
        ptr::write_unaligned(err_ptr, data);
        if !old_trace.is_null() {
            core_app::krnl_free(old_trace as *mut c_void);
        }
    }
}

pub fn report_unhandled_error(err_ptr: *const ErrorInfoData) {
    if err_ptr.is_null() {
        return;
    }
    let data = unsafe { ptr::read_unaligned(err_ptr) };
    let code = data.code;
    let msg = if data.msg.is_null() {
        std::borrow::Cow::Borrowed("")
    } else {
        unsafe { CStr::from_ptr(data.msg).to_string_lossy() }
    };
    let src = if data.source.is_null() {
        std::borrow::Cow::Borrowed("")
    } else {
        unsafe { CStr::from_ptr(data.source).to_string_lossy() }
    };
    let trace = if data.trace.is_null() {
        std::borrow::Cow::Borrowed("")
    } else {
        unsafe { CStr::from_ptr(data.trace).to_string_lossy() }
    };
    if !trace.is_empty() && trace != src {
        eprintln!("[未捕获错误 {code}] {msg} (来源: {src}, 调用栈: {trace})");
    } else if !src.is_empty() {
        eprintln!("[未捕获错误 {code}] {msg} (来源: {src})");
    } else if !trace.is_empty() {
        eprintln!("[未捕获错误 {code}] {msg} (调用栈: {trace})");
    } else {
        eprintln!("[未捕获错误 {code}] {msg}");
    }
}

pub fn release_task(task_id: i64) {
    rt().release_task(task_id);
}
