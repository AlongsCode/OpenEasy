//! Zero-dependency cross-platform stackless async coroutine runtime for `ert`.
//! Bridges LLVM `presplitcoroutine` (`@异步 = 真` subprograms compiled by `easycl`),
//! built-in async primitives (`异步`, `等待`, `异步延时`, `等待全部`), and external Tokio-based
//! support libraries (such as `互联网扩展支持库 enet`) via `NotifyLib/NotifySys::NAS_GET_ASYNC_VTABLE (1045)`.
//! Components:

use core::cell::Cell;
use core::cmp::Reverse;
use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr::{self, NonNull};
use core::slice;
use std::collections::{BinaryHeap, HashMap, VecDeque};
use std::sync::atomic::{AtomicI64, AtomicU32, AtomicUsize, Ordering};
use std::sync::{Arc, Condvar, Mutex, OnceLock};
use std::thread;
use std::time::{Duration, Instant};

use edk::abi::{
    AsyncVTable, Bool, DataType, ErrorInfoData, JsonBox, JsonHandle, MDataInf,
    PfnBlockingFallibleThunk, PfnBlockingThunk, PfnCoroResume, PfnTaskCompleteCb,
    ASYNC_ABI_VERSION, DT_IS_VAR, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME,
    SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT,
    SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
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

fn clone_text_to_krnl(bytes: &[u8]) -> *mut c_char {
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

// 2. Task Registry & Multi-Thread Coroutine Executor + Timer Wheel

enum Waiter {
    Coro {
        resume_fn: PfnCoroResume,
        hdl: usize,
    },
    Callback {
        cb: PfnTaskCompleteCb,
        ctx: usize,
    },
}

struct TaskState {
    done: bool,
    cancelled: bool,
    value: StoredValue,
    error: Option<(i32, Vec<u8>, Vec<u8>, Vec<u8>)>,
    waiters: Vec<Waiter>,
}

struct TaskCell {
    ref_count: AtomicU32,
    state: Mutex<TaskState>,
    cv: Condvar,
}

impl TaskCell {
    fn new() -> Self {
        Self {
            ref_count: AtomicU32::new(1),
            state: Mutex::new(TaskState {
                done: false,
                cancelled: false,
                value: StoredValue::Null,
                error: None,
                waiters: Vec::new(),
            }),
            cv: Condvar::new(),
        }
    }
}

struct CoroJob {
    task_id: Option<i64>,
    resume_fn: PfnCoroResume,
    hdl: usize,
}

fn panic_payload_message(payload: Box<dyn std::any::Any + Send>) -> String {
    if let Some(s) = payload.downcast_ref::<&str>() {
        if s.is_empty() {
            "worker panic".to_owned()
        } else {
            format!("worker panic: {s}")
        }
    } else if let Some(s) = payload.downcast_ref::<String>() {
        if s.is_empty() {
            "worker panic".to_owned()
        } else {
            format!("worker panic: {s}")
        }
    } else {
        "worker panic".to_owned()
    }
}

enum BlockingKind {
    Plain(PfnBlockingThunk),
    Fallible(PfnBlockingFallibleThunk),
}

struct BlockingJob {
    task_id: i64,
    kind: BlockingKind,
    env: usize,
}

unsafe fn free_owned_mdata(slot: &MDataInf) {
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

const TASK_SHARDS: usize = 64;
const MAX_INLINE_CORO_DEPTH: u32 = 8;

thread_local! {
    static ON_CORO_WORKER: Cell<bool> = const { Cell::new(false) };
    static INLINE_CORO_DEPTH: Cell<u32> = const { Cell::new(0) };
}

struct AsyncExecutor {
    next_id: AtomicI64,
    tasks: [Mutex<HashMap<i64, Arc<TaskCell>>>; TASK_SHARDS],
    coro_q: (Mutex<VecDeque<CoroJob>>, Condvar),
    coro_started: OnceLock<()>,
    block_q: (Mutex<VecDeque<BlockingJob>>, Condvar),
    block_started: OnceLock<()>,
    timers: (Mutex<BinaryHeap<Reverse<(Instant, i64, bool)>>>, Condvar),
    timer_started: OnceLock<()>,
}

static RUNTIME: OnceLock<AsyncExecutor> = OnceLock::new();

fn rt() -> &'static AsyncExecutor {
    RUNTIME.get_or_init(|| AsyncExecutor {
        next_id: AtomicI64::new(1),
        tasks: core::array::from_fn(|_| Mutex::new(HashMap::new())),
        coro_q: (Mutex::new(VecDeque::new()), Condvar::new()),
        coro_started: OnceLock::new(),
        block_q: (Mutex::new(VecDeque::new()), Condvar::new()),
        block_started: OnceLock::new(),
        timers: (Mutex::new(BinaryHeap::new()), Condvar::new()),
        timer_started: OnceLock::new(),
    })
}

impl AsyncExecutor {
    fn ensure_coro_workers(&'static self) {
        self.coro_started.get_or_init(|| {
            let n = thread::available_parallelism()
                .map(|v| v.get())
                .unwrap_or(4)
                .clamp(2, 16);
            for i in 0..n {
                let _ = thread::Builder::new()
                    .name(format!("ert-async-{i}"))
                    .spawn(move || {
                        ON_CORO_WORKER.with(|f| f.set(true));
                        loop {
                        let job = {
                            let (lock, cv) = &self.coro_q;
                            let mut q = lock.lock().unwrap_or_else(|e| e.into_inner());
                            while q.is_empty() {
                                q = cv.wait(q).unwrap_or_else(|e| e.into_inner());
                            }
                            q.pop_front()
                        };
                        if let Some(job) = job {
                            // Invoke via `C-unwind` (identical calling convention to `C`) so
                            // LLVM preserves the `catch_unwind` landing pad instead of assuming
                            // `nounwind` across the indirect FFI call.
                            let resume: unsafe extern "C-unwind" fn(*mut c_void) =
                                unsafe { core::mem::transmute(job.resume_fn) };
                            if let Err(payload) =
                                std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
                                    resume(job.hdl as *mut c_void);
                                }))
                            {
                                let msg = panic_payload_message(payload);
                                if let Some(tid) = job.task_id {
                                    let src = b"async_rt::coro_worker".to_vec();
                                    self.complete_error_with_trace(
                                        tid,
                                        -1,
                                        msg.into_bytes(),
                                        src.clone(),
                                        src,
                                    );
                                } else {
                                    eprintln!(
                                        "[ert-async] coroutine worker caught panic (hdl={:#x}): {msg}",
                                        job.hdl
                                    );
                                }
                            }
                        }
                    }
                    });
            }
        });
    }

    fn ensure_blocking_workers(&'static self) {
        self.block_started.get_or_init(|| {
            for i in 0..8 {
                let _ = thread::Builder::new()
                    .name(format!("ert-block-{i}"))
                    .spawn(move || loop {
                        let job = {
                            let (lock, cv) = &self.block_q;
                            let mut q = lock.lock().unwrap_or_else(|e| e.into_inner());
                            while q.is_empty() {
                                q = cv.wait(q).unwrap_or_else(|e| e.into_inner());
                            }
                            q.pop_front()
                        };
                        if let Some(job) = job {
                            let mut ret = MDataInf::zeroed();
                            match job.kind {
                                BlockingKind::Plain(run_fn) => {
                                    let f: unsafe extern "C-unwind" fn(*mut c_void, *mut MDataInf) =
                                        unsafe { core::mem::transmute(run_fn) };
                                    if let Err(payload) = std::panic::catch_unwind(
                                        std::panic::AssertUnwindSafe(|| unsafe {
                                            f(job.env as *mut c_void, &mut ret);
                                        }),
                                    ) {
                                        // Do not inspect or free `ret` after an unwind: out-params
                                        // may be partially initialized. Complete with error so
                                        // waiters always wake up with a failure status.
                                        let msg = panic_payload_message(payload).into_bytes();
                                        let src = b"async_rt::blocking_worker".to_vec();
                                        self.complete_error_with_trace(
                                            job.task_id,
                                            -1,
                                            msg,
                                            src.clone(),
                                            src,
                                        );
                                        continue;
                                    }
                                    let val = unsafe { StoredValue::from_mdata(&ret) };
                                    unsafe { free_owned_mdata(&ret) };
                                    self.complete_value(job.task_id, val);
                                }
                                BlockingKind::Fallible(run_fn) => {
                                    let mut err = ErrorInfoData::zeroed();
                                    let f: unsafe extern "C-unwind" fn(
                                        *mut c_void,
                                        *mut MDataInf,
                                        *mut ErrorInfoData,
                                    ) = unsafe { core::mem::transmute(run_fn) };
                                    if let Err(payload) = std::panic::catch_unwind(
                                        std::panic::AssertUnwindSafe(|| unsafe {
                                            f(job.env as *mut c_void, &mut ret, &mut err);
                                        }),
                                    ) {
                                        // Do not inspect or free potentially torn `ret`/`err`.
                                        let msg = panic_payload_message(payload).into_bytes();
                                        let src = b"async_rt::blocking_worker".to_vec();
                                        self.complete_error_with_trace(
                                            job.task_id,
                                            -1,
                                            msg,
                                            src.clone(),
                                            src,
                                        );
                                        continue;
                                    }
                                    let ecode = { err.code };
                                    if ecode != 0 {
                                        let msg = unsafe {
                                            if err.msg.is_null() {
                                                Vec::new()
                                            } else {
                                                let b = CStr::from_ptr(err.msg).to_bytes().to_vec();
                                                core_app::krnl_free(err.msg as *mut c_void);
                                                b
                                            }
                                        };
                                        let src = unsafe {
                                            if err.source.is_null() {
                                                Vec::new()
                                            } else {
                                                let b =
                                                    CStr::from_ptr(err.source).to_bytes().to_vec();
                                                core_app::krnl_free(err.source as *mut c_void);
                                                b
                                            }
                                        };
                                        let trace = unsafe {
                                            if err.trace.is_null() {
                                                src.clone()
                                            } else {
                                                let b =
                                                    CStr::from_ptr(err.trace).to_bytes().to_vec();
                                                core_app::krnl_free(err.trace as *mut c_void);
                                                if b.is_empty() { src.clone() } else { b }
                                            }
                                        };
                                        unsafe { free_owned_mdata(&ret) };
                                        self.complete_error_with_trace(
                                            job.task_id,
                                            ecode,
                                            msg,
                                            src,
                                            trace,
                                        );
                                    } else {
                                        if !err.msg.is_null() {
                                            core_app::krnl_free(err.msg as *mut c_void);
                                        }
                                        if !err.source.is_null() {
                                            core_app::krnl_free(err.source as *mut c_void);
                                        }
                                        if !err.trace.is_null() {
                                            core_app::krnl_free(err.trace as *mut c_void);
                                        }
                                        let val = unsafe { StoredValue::from_mdata(&ret) };
                                        unsafe { free_owned_mdata(&ret) };
                                        self.complete_value(job.task_id, val);
                                    }
                                }
                            }
                        }
                    });
            }
        });
    }

    fn ensure_timer_thread(&'static self) {
        self.timer_started.get_or_init(|| {
            let _ = thread::Builder::new()
                .name("ert-async-timer".into())
                .spawn(move || {
                    let (lock, cv) = &self.timers;
                    loop {
                        let mut expired = Vec::new();
                        {
                            let mut heap = lock.lock().unwrap();
                            loop {
                                let now = Instant::now();
                                if let Some(&Reverse((when, _, _))) = heap.peek() {
                                    if when <= now {
                                        if let Some(Reverse((_, tid, is_timeout_zero))) = heap.pop()
                                        {
                                            expired.push((tid, is_timeout_zero));
                                        }
                                        continue;
                                    }
                                    if !expired.is_empty() {
                                        break;
                                    }
                                    let wait = when.saturating_duration_since(now);
                                    let (g, _) = cv.wait_timeout(heap, wait).unwrap();
                                    heap = g;
                                } else {
                                    if !expired.is_empty() {
                                        break;
                                    }
                                    heap = cv.wait(heap).unwrap();
                                }
                            }
                        }
                        for (tid, is_timeout_zero) in expired {
                            let res = if is_timeout_zero { 0 } else { 1 };
                            self.complete_value(tid, StoredValue::Scalar(SDT_BOOL, res));
                        }
                    }
                });
        });
    }

    fn enqueue_coro(&'static self, resume_fn: PfnCoroResume, hdl: *mut c_void) {
        self.enqueue_coro_with_task(None, resume_fn, hdl);
    }

    fn enqueue_coro_with_task(
        &'static self,
        task_id: Option<i64>,
        resume_fn: PfnCoroResume,
        hdl: *mut c_void,
    ) {
        self.ensure_coro_workers();
        let (lock, cv) = &self.coro_q;
        {
            let mut q = lock.lock().unwrap_or_else(|e| e.into_inner());
            q.push_back(CoroJob {
                task_id,
                resume_fn,
                hdl: hdl as usize,
            });
        }
        cv.notify_one();
    }

    #[inline]
    fn task_shard(&self, id: i64) -> &Mutex<HashMap<i64, Arc<TaskCell>>> {
        &self.tasks[(id as usize) & (TASK_SHARDS - 1)]
    }

    pub fn create_task(&self) -> i64 {
        let id = self.next_id.fetch_add(1, Ordering::Relaxed);
        let cell = Arc::new(TaskCell::new());
        if let Ok(mut map) = self.task_shard(id).lock() {
            map.insert(id, cell);
        }
        id
    }

    fn get_task(&self, id: i64) -> Option<Arc<TaskCell>> {
        if id <= 0 {
            return None;
        }
        self.task_shard(id).lock().ok().and_then(|m| m.get(&id).cloned())
    }

    pub fn retain_task(&self, id: i64) {
        if let Some(cell) = self.get_task(id) {
            cell.ref_count.fetch_add(1, Ordering::Relaxed);
        }
    }

    pub fn release_task(&self, id: i64) {
        if id <= 0 {
            return;
        }
        if let Ok(mut map) = self.task_shard(id).lock() {
            if let Some(cell) = map.get(&id) {
                if cell.ref_count.fetch_sub(1, Ordering::AcqRel) <= 1 {
                    map.remove(&id);
                }
            }
        }
    }

    pub fn cancel_task(&'static self, id: i64) {
        let Some(cell) = self.get_task(id) else {
            return;
        };
        let waiters = {
            let mut st = cell.state.lock().unwrap();
            if st.done {
                return;
            }
            st.cancelled = true;
            st.done = true;
            st.value = StoredValue::Null;
            cell.cv.notify_all();
            core::mem::take(&mut st.waiters)
        };
        self.wake_waiters(id, waiters);
    }

    pub fn is_done(&self, id: i64) -> bool {
        let Some(cell) = self.get_task(id) else {
            return true;
        };
        cell.state.lock().map(|s| s.done).unwrap_or(true)
    }

    pub fn complete_value(&'static self, id: i64, val: StoredValue) {
        let Some(cell) = self.get_task(id) else {
            return;
        };
        let waiters = {
            let mut st = cell.state.lock().unwrap();
            if st.done {
                return;
            }
            st.done = true;
            st.value = val;
            cell.cv.notify_all();
            core::mem::take(&mut st.waiters)
        };
        self.wake_waiters(id, waiters);
    }

    pub fn complete_error(&'static self, id: i64, code: i32, msg: Vec<u8>, source: Vec<u8>) {
        let trace = source.clone();
        self.complete_error_with_trace(id, code, msg, source, trace);
    }

    pub fn complete_error_with_trace(
        &'static self,
        id: i64,
        code: i32,
        msg: Vec<u8>,
        source: Vec<u8>,
        trace: Vec<u8>,
    ) {
        let Some(cell) = self.get_task(id) else {
            return;
        };
        let norm_code = if code == 0 { -1 } else { code };
        let eff_trace = if trace.is_empty() {
            source.clone()
        } else {
            trace
        };
        let waiters = {
            let mut st = cell.state.lock().unwrap();
            if st.done {
                return;
            }
            st.done = true;
            st.value = StoredValue::Null;
            st.error = Some((norm_code, msg, source, eff_trace));
            cell.cv.notify_all();
            core::mem::take(&mut st.waiters)
        };
        self.wake_waiters(id, waiters);
    }

    pub fn take_error(&self, id: i64, out_err: *mut ErrorInfoData) -> bool {
        let Some(cell) = self.get_task(id) else {
            return false;
        };
        let st = cell.state.lock().unwrap();
        let Some((code, msg, src, trace)) = st.error.as_ref() else {
            return false;
        };
        if !out_err.is_null() {
            unsafe {
                let prev = ptr::read_unaligned(out_err);
                if !prev.msg.is_null() {
                    core_app::krnl_free(prev.msg as *mut c_void);
                }
                if !prev.source.is_null() {
                    core_app::krnl_free(prev.source as *mut c_void);
                }
                if !prev.trace.is_null() {
                    core_app::krnl_free(prev.trace as *mut c_void);
                }
                ptr::write_unaligned(
                    out_err,
                    ErrorInfoData {
                        code: *code,
                        msg: clone_text_to_krnl(msg),
                        source: clone_text_to_krnl(src),
                        trace: clone_text_to_krnl(trace),
                    },
                );
            }
        }
        true
    }

    fn wake_waiters(&'static self, task_id: i64, waiters: Vec<Waiter>) {
        let can_inline = waiters.len() == 1 && ON_CORO_WORKER.with(|f| f.get());
        for w in waiters {
            match w {
                Waiter::Coro { resume_fn, hdl } => {
                    let depth = INLINE_CORO_DEPTH.with(|d| d.get());
                    if can_inline && depth < MAX_INLINE_CORO_DEPTH {
                        INLINE_CORO_DEPTH.with(|d| d.set(depth + 1));
                        let resume: unsafe extern "C-unwind" fn(*mut c_void) =
                            unsafe { core::mem::transmute(resume_fn) };
                        let res = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
                            resume(hdl as *mut c_void);
                        }));
                        INLINE_CORO_DEPTH.with(|d| d.set(depth));
                        if let Err(payload) = res {
                            let msg = panic_payload_message(payload);
                            eprintln!(
                                "[ert-async] inline coroutine resume caught panic (hdl={hdl:#x}): {msg}"
                            );
                        }
                    } else {
                        self.enqueue_coro(resume_fn, hdl as *mut c_void);
                    }
                }
                Waiter::Callback { cb, ctx } => {
                    let cb_fn: unsafe extern "C-unwind" fn(i64, *mut c_void) =
                        unsafe { core::mem::transmute(cb) };
                    if let Err(payload) =
                        std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
                            cb_fn(task_id, ctx as *mut c_void);
                        }))
                    {
                        let msg = panic_payload_message(payload);
                        eprintln!(
                            "[ert-async] completion callback panicked for task {task_id}: {msg}"
                        );
                    }
                }
            }
        }
    }

    pub fn try_poll_coro(
        &self,
        awaited_id: i64,
        resume_fn: PfnCoroResume,
        coro_hdl: *mut c_void,
        out_val: *mut MDataInf,
    ) -> bool {
        let Some(cell) = self.get_task(awaited_id) else {
            unsafe { StoredValue::Null.write_to_mdata(out_val) };
            return true;
        };
        let mut st = cell.state.lock().unwrap();
        if st.done {
            unsafe { st.value.write_to_mdata(out_val) };
            true
        } else {
            st.waiters.push(Waiter::Coro {
                resume_fn,
                hdl: coro_hdl as usize,
            });
            false
        }
    }

    pub fn take_result(&self, awaited_id: i64, out_val: *mut MDataInf) -> bool {
        let Some(cell) = self.get_task(awaited_id) else {
            unsafe { StoredValue::Null.write_to_mdata(out_val) };
            return false;
        };
        let st = cell.state.lock().unwrap();
        if st.done {
            unsafe { st.value.write_to_mdata(out_val) };
            true
        } else {
            unsafe { StoredValue::Null.write_to_mdata(out_val) };
            false
        }
    }

    pub fn block_on(&self, task_id: i64, out_val: *mut MDataInf) -> bool {
        let Some(cell) = self.get_task(task_id) else {
            unsafe { StoredValue::Null.write_to_mdata(out_val) };
            return false;
        };
        let mut st = cell.state.lock().unwrap();
        while !st.done {
            st = cell.cv.wait(st).unwrap();
        }
        unsafe { st.value.write_to_mdata(out_val) };
        true
    }

    pub fn on_complete(&self, task_id: i64, cb: PfnTaskCompleteCb, ctx: *mut c_void) -> bool {
        let Some(cell) = self.get_task(task_id) else {
            return true;
        };
        let mut st = cell.state.lock().unwrap();
        if st.done {
            true
        } else {
            st.waiters.push(Waiter::Callback {
                cb,
                ctx: ctx as usize,
            });
            false
        }
    }

    pub fn spawn_blocking(&'static self, run_fn: PfnBlockingThunk, env: *mut c_void) -> i64 {
        self.ensure_blocking_workers();
        let tid = self.create_task();
        let (lock, cv) = &self.block_q;
        {
            let mut q = lock.lock().unwrap();
            q.push_back(BlockingJob {
                task_id: tid,
                kind: BlockingKind::Plain(run_fn),
                env: env as usize,
            });
        }
        cv.notify_one();
        tid
    }

    pub fn spawn_blocking_fallible(
        &'static self,
        run_fn: PfnBlockingFallibleThunk,
        env: *mut c_void,
    ) -> i64 {
        self.ensure_blocking_workers();
        let tid = self.create_task();
        let (lock, cv) = &self.block_q;
        {
            let mut q = lock.lock().unwrap();
            q.push_back(BlockingJob {
                task_id: tid,
                kind: BlockingKind::Fallible(run_fn),
                env: env as usize,
            });
        }
        cv.notify_one();
        tid
    }

    pub fn sleep_ms(&'static self, ms: i32) -> i64 {
        let tid = self.create_task();
        if ms <= 0 {
            self.complete_value(tid, StoredValue::Scalar(SDT_BOOL, 1));
            return tid;
        }
        self.ensure_timer_thread();
        let deadline = Instant::now() + Duration::from_millis(ms as u64);
        let (lock, cv) = &self.timers;
        {
            let mut heap = lock.lock().unwrap();
            heap.push(Reverse((deadline, tid, false)));
        }
        cv.notify_one();
        tid
    }

    pub fn join_all(&'static self, ids: &[i64]) -> i64 {
        self.join_all_timeout(ids, 0)
    }

    pub fn join_all_timeout(&'static self, ids: &[i64], timeout_ms: i32) -> i64 {
        let parent_id = self.create_task();
        if ids.is_empty() {
            self.complete_value(parent_id, StoredValue::Scalar(SDT_BOOL, 1));
            return parent_id;
        }

        struct JoinState {
            remaining: AtomicUsize,
            parent_id: i64,
        }

        unsafe extern "C" fn on_child_done(_child_id: i64, ctx: *mut c_void) {
            let arc = Arc::from_raw(ctx as *const JoinState);
            if arc.remaining.fetch_sub(1, Ordering::AcqRel) == 1 {
                rt().complete_value(arc.parent_id, StoredValue::Scalar(SDT_BOOL, 1));
            }
        }

        let state = Arc::new(JoinState {
            remaining: AtomicUsize::new(ids.len() + 1), // +1 sentinel so parent can't complete mid-loop
            parent_id,
        });

        for &cid in ids {
            let raw = Arc::into_raw(Arc::clone(&state)) as *mut c_void;
            if self.on_complete(cid, on_child_done, raw) {
                unsafe {
                    let _ = Arc::from_raw(raw as *const JoinState);
                }
                state.remaining.fetch_sub(1, Ordering::AcqRel);
            }
        }
        if state.remaining.fetch_sub(1, Ordering::AcqRel) == 1 {
            self.complete_value(parent_id, StoredValue::Scalar(SDT_BOOL, 1));
            return parent_id;
        }
        if timeout_ms > 0 {
            self.ensure_timer_thread();
            let deadline = Instant::now() + Duration::from_millis(timeout_ms as u64);
            let (lock, cv) = &self.timers;
            {
                let mut heap = lock.lock().unwrap();
                heap.push(Reverse((deadline, parent_id, true)));
            }
            cv.notify_one();
        }
        parent_id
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

mod abi_impl {
    use super::*;

    pub unsafe extern "C" fn create_task() -> i64 {
        rt().create_task()
    }
    pub unsafe extern "C" fn retain_task(task_id: i64) {
        rt().retain_task(task_id);
    }
    pub unsafe extern "C" fn release_task(task_id: i64) {
        rt().release_task(task_id);
    }
    pub unsafe extern "C" fn cancel_task(task_id: i64) {
        rt().cancel_task(task_id);
    }
    pub unsafe extern "C" fn is_done(task_id: i64) -> Bool {
        if rt().is_done(task_id) { 1 } else { 0 }
    }
    pub unsafe extern "C" fn complete_mdata(task_id: i64, val: *const MDataInf) {
        let v = StoredValue::from_mdata(val);
        rt().complete_value(task_id, v);
    }
    pub unsafe extern "C" fn complete_text_utf8(task_id: i64, ptr_u8: *const u8, len: usize) {
        let bytes = if ptr_u8.is_null() || len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(ptr_u8, len).to_vec()
        };
        rt().complete_value(task_id, StoredValue::Text(bytes));
    }
    pub unsafe extern "C" fn complete_bin(task_id: i64, ptr_u8: *const u8, len: usize) {
        let bytes = if ptr_u8.is_null() || len == 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(ptr_u8, len).to_vec()
        };
        rt().complete_value(task_id, StoredValue::Bin(bytes));
    }
    pub unsafe extern "C" fn complete_i64(task_id: i64, val: i64) {
        rt().complete_value(task_id, StoredValue::Scalar(SDT_INT64, val as u64));
    }
    pub unsafe extern "C" fn try_poll_coro(
        awaited_task_id: i64,
        resume_fn: PfnCoroResume,
        coro_hdl: *mut c_void,
        out_val: *mut MDataInf,
    ) -> Bool {
        if rt().try_poll_coro(awaited_task_id, resume_fn, coro_hdl, out_val) {
            1
        } else {
            0
        }
    }
    pub unsafe extern "C" fn take_result(awaited_task_id: i64, out_val: *mut MDataInf) -> Bool {
        if rt().take_result(awaited_task_id, out_val) {
            1
        } else {
            0
        }
    }
    pub unsafe extern "C" fn block_on(task_id: i64, out_val: *mut MDataInf) -> Bool {
        if rt().block_on(task_id, out_val) {
            1
        } else {
            0
        }
    }
    pub unsafe extern "C" fn on_complete(
        task_id: i64,
        cb: PfnTaskCompleteCb,
        ctx: *mut c_void,
    ) -> Bool {
        if rt().on_complete(task_id, cb, ctx) {
            1
        } else {
            0
        }
    }
    pub unsafe extern "C" fn spawn_coro(resume_fn: PfnCoroResume, coro_hdl: *mut c_void) {
        rt().enqueue_coro(resume_fn, coro_hdl);
    }
    pub unsafe extern "C" fn spawn_blocking(run_fn: PfnBlockingThunk, env: *mut c_void) -> i64 {
        rt().spawn_blocking(run_fn, env)
    }
    pub unsafe extern "C" fn sleep_ms(ms: i32) -> i64 {
        rt().sleep_ms(ms)
    }
    pub unsafe extern "C" fn join_all(task_ids: *const i64, count: i32) -> i64 {
        if task_ids.is_null() || count <= 0 {
            return rt().join_all(&[]);
        }
        let ids = slice::from_raw_parts(task_ids, count as usize);
        rt().join_all(ids)
    }
    pub unsafe extern "C" fn complete_error(
        task_id: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
    ) {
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
    }
    pub unsafe extern "C" fn take_error(task_id: i64, out_err: *mut ErrorInfoData) -> Bool {
        if rt().take_error(task_id, out_err) { 1 } else { 0 }
    }
    pub unsafe extern "C" fn join_all_timeout(
        task_ids: *const i64,
        count: i32,
        timeout_ms: i32,
    ) -> i64 {
        if task_ids.is_null() || count <= 0 {
            return rt().join_all_timeout(&[], timeout_ms);
        }
        let ids = slice::from_raw_parts(task_ids, count as usize);
        rt().join_all_timeout(ids, timeout_ms)
    }
    pub unsafe extern "C" fn spawn_blocking_fallible(
        run_fn: PfnBlockingFallibleThunk,
        env: *mut c_void,
    ) -> i64 {
        rt().spawn_blocking_fallible(run_fn, env)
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
    }
}

static ASYNC_VTABLE: AsyncVTable = AsyncVTable {
    abi_version: ASYNC_ABI_VERSION,
    struct_size: size_of::<AsyncVTable>() as u32,
    create_task: abi_impl::create_task,
    retain_task: abi_impl::retain_task,
    release_task: abi_impl::release_task,
    cancel_task: abi_impl::cancel_task,
    is_done: abi_impl::is_done,
    complete_mdata: abi_impl::complete_mdata,
    complete_text_utf8: abi_impl::complete_text_utf8,
    complete_bin: abi_impl::complete_bin,
    complete_i64: abi_impl::complete_i64,
    try_poll_coro: abi_impl::try_poll_coro,
    take_result: abi_impl::take_result,
    block_on: abi_impl::block_on,
    on_complete: abi_impl::on_complete,
    spawn_coro: abi_impl::spawn_coro,
    spawn_blocking: abi_impl::spawn_blocking,
    sleep_ms: abi_impl::sleep_ms,
    join_all: abi_impl::join_all,
    complete_error: abi_impl::complete_error,
    take_error: abi_impl::take_error,
    join_all_timeout: abi_impl::join_all_timeout,
    spawn_blocking_fallible: abi_impl::spawn_blocking_fallible,
    complete_error_trace: abi_impl::complete_error_trace,
};

#[inline]
pub fn vtable() -> &'static AsyncVTable {
    &ASYNC_VTABLE
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn async_timer_join_and_coro_resume() {
        // 1. 200 concurrent 30ms timers joined via join_all complete in parallel (~30-150ms, not 6s!)
        let start = Instant::now();
        let ids: Vec<i64> = (0..200).map(|_| sleep_ms(30)).collect();
        let joined = join_all(&ids);
        let mut out = MDataInf::zeroed();
        assert!(block_on(joined, &mut out));
        assert_eq!({ out.dt_data_type }, SDT_BOOL);
        assert_eq!(unsafe { out.value.bool_val }, 1);
        assert!(start.elapsed() < Duration::from_secs(2));
        for id in ids {
            release_task(id);
        }
        release_task(joined);

        // 2. Simulated LLVM coroutine suspend -> wake -> resume -> complete with text payload
        struct FakeCoro {
            awaited: i64,
            self_task: i64,
            step: AtomicU32,
        }
        unsafe extern "C" fn fake_resume(hdl: *mut c_void) {
            let c = Box::from_raw(hdl as *mut FakeCoro);
            let s = c.step.fetch_add(1, Ordering::AcqRel);
            if s == 0 {
                let mut tmp = MDataInf::zeroed();
                assert!(take_result(c.awaited, &mut tmp));
                assert_eq!({ tmp.value.int_val }, 42);
                let vt = vtable();
                (vt.complete_text_utf8)(c.self_task, b"coro_ok".as_ptr(), 7);
            }
        }
        let child = create_task();
        let parent = create_task();
        let coro = Box::into_raw(Box::new(FakeCoro {
            awaited: child,
            self_task: parent,
            step: AtomicU32::new(0),
        })) as *mut c_void;
        let mut tmp = MDataInf::zeroed();
        assert!(!try_poll_coro(child, fake_resume, coro, &mut tmp));
        // Complete child from another thread -> wakes fake_resume on worker pool -> completes parent!
        let mut v42 = MDataInf::zeroed();
        v42.dt_data_type = SDT_INT;
        v42.value.int_val = 42;
        complete_mdata(child, &v42);

        let mut parent_out = MDataInf::zeroed();
        assert!(block_on(parent, &mut parent_out));
        assert_eq!({ parent_out.dt_data_type }, SDT_TEXT);
        let s = unsafe { CStr::from_ptr(parent_out.value.text_ptr).to_str().unwrap() };
        assert_eq!(s, "coro_ok");
        core_app::krnl_free(unsafe { parent_out.value.text_ptr as *mut c_void });
        release_task(child);
        release_task(parent);
    }

    #[test]
    fn async_error_and_join_timeout() {
        // 1. complete_error -> take_error round-trip
        let tid = create_task();
        complete_error(tid, 404, b"not found".to_vec(), b"FetchUser".to_vec());
        let mut out = MDataInf::zeroed();
        assert!(block_on(tid, &mut out));
        let mut err = ErrorInfoData::zeroed();
        assert!(take_error(tid, &mut err));
        assert_eq!({ err.code }, 404);
        let msg = unsafe { CStr::from_ptr(err.msg).to_str().unwrap() };
        let src = unsafe { CStr::from_ptr(err.source).to_str().unwrap() };
        let tr0 = unsafe { CStr::from_ptr(err.trace).to_str().unwrap() };
        assert_eq!(msg, "not found");
        assert_eq!(src, "FetchUser");
        assert_eq!(tr0, "FetchUser");
        // Verify logical propagation frame prepending (dedups duplicate origin, prepends outer callers)
        prepend_error_frame(&mut err, b"FetchUser");
        prepend_error_frame(&mut err, b"LoadProfile");
        prepend_error_frame(&mut err, b"HandleOrder");
        let tr1 = unsafe { CStr::from_ptr(err.trace).to_str().unwrap() };
        assert_eq!(tr1, "HandleOrder -> LoadProfile -> FetchUser");
        core_app::krnl_free(err.msg as *mut c_void);
        core_app::krnl_free(err.source as *mut c_void);
        core_app::krnl_free(err.trace as *mut c_void);
        release_task(tid);

        // 2. join_all_timeout triggers 0 on timeout and 1 when within deadline
        let slow = sleep_ms(300);
        let joined_to = join_all_timeout(&[slow], 30);
        let mut to_out = MDataInf::zeroed();
        assert!(block_on(joined_to, &mut to_out));
        assert_eq!(unsafe { to_out.value.bool_val }, 0);
        release_task(joined_to);
        release_task(slow);

        let fast = sleep_ms(15);
        let joined_ok = join_all_timeout(&[fast], 500);
        let mut ok_out = MDataInf::zeroed();
        assert!(block_on(joined_ok, &mut ok_out));
        assert_eq!(unsafe { ok_out.value.bool_val }, 1);
        release_task(joined_ok);
        release_task(fast);
    }

    #[test]
    fn stored_value_json_clone_and_drop_keeps_refcount_valid() {
        use edk::abi::JsonKind;

        // Allocate a JsonNode with string payload (refcount == 1).
        let node = json::JsonNode::alloc_null();
        unsafe {
            (*node).kind = JsonKind::STRING;
            (*node).str_val = "async_json_payload".to_owned();
            assert_eq!((*node).refcount.load(Ordering::Acquire), 1);
        }

        // Convert from MDataInf (retains a ref: refcount 1 -> 2).
        let mut jb = JsonBox {
            handle: json::as_handle(node),
        };
        let mut src = MDataInf::zeroed();
        src.dt_data_type = JSON_DATA_TYPE;
        src.value.compound_data = (&mut jb as *mut JsonBox) as *mut c_void;
        let v0 = unsafe { StoredValue::from_mdata(&src) };
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 2);
        }

        // Release our initial local reference; `v0` alone keeps the node alive (refcount == 1).
        json::dec_ref(node);
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 1);
            assert_eq!((*node).str_val, "async_json_payload");
        }

        // Clone multiple times and confirm every clone increments the refcount.
        let v1 = v0.clone();
        let v2 = v0.clone();
        let v3 = v1.clone();
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 4);
        }

        drop(v1);
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 3);
            assert_eq!((*node).str_val, "async_json_payload");
        }

        drop(v2);
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 2);
            assert_eq!((*node).str_val, "async_json_payload");
        }

        // Round-trip through write_to_mdata / free_owned_mdata while clones are live.
        let mut dst = MDataInf::zeroed();
        unsafe { v3.write_to_mdata(&mut dst) };
        assert_eq!({ dst.dt_data_type }, JSON_DATA_TYPE);
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 3);
            let out_box = dst.value.compound_data as *const JsonBox;
            assert!(!out_box.is_null());
            let out_node = json::as_node((*out_box).handle);
            assert_eq!(out_node, node);
            assert_eq!((*out_node).str_val, "async_json_payload");
            free_owned_mdata(&dst);
            assert_eq!((*node).refcount.load(Ordering::Acquire), 2);
        }

        drop(v0);
        unsafe {
            assert_eq!((*node).refcount.load(Ordering::Acquire), 1);
            assert_eq!((*node).str_val, "async_json_payload");
        }

        // Final drop deallocates cleanly with no double-free.
        drop(v3);

        // Null JSON handle clones and writes cleanly.
        let null_json = StoredValue::Json(None);
        let null_clone = null_json.clone();
        let mut null_dst = MDataInf::zeroed();
        unsafe {
            null_clone.write_to_mdata(&mut null_dst);
            assert_eq!({ null_dst.dt_data_type }, JSON_DATA_TYPE);
            let out_box = null_dst.value.compound_data as *const JsonBox;
            assert!(!out_box.is_null());
            assert!((*out_box).handle.is_null());
            free_owned_mdata(&null_dst);
        }
        drop(null_clone);
        drop(null_json);
    }

    #[test]
    fn blocking_worker_panic_completes_task_with_error_and_wakes_waiters() {
        unsafe extern "C-unwind" fn panic_plain(_env: *mut c_void, out_ret: *mut MDataInf) {
            // Simulate a partially written output before panicking.
            (*out_ret).dt_data_type = SDT_INT;
            (*out_ret).value.int_val = 999;
            panic!("plain worker boom");
        }
        unsafe extern "C-unwind" fn panic_fallible(
            _env: *mut c_void,
            out_ret: *mut MDataInf,
            _out_err: *mut ErrorInfoData,
        ) {
            (*out_ret).dt_data_type = SDT_INT;
            (*out_ret).value.int_val = 888;
            panic!("{}", String::from("fallible worker boom"));
        }
        unsafe extern "C" fn healthy_plain(_env: *mut c_void, out_ret: *mut MDataInf) {
            (*out_ret).dt_data_type = SDT_INT;
            (*out_ret).value.int_val = 77;
        }

        // 1. Plain blocking worker panic wakes waiter thread with error, not zeroed/partial value.
        let plain_fn: PfnBlockingThunk = unsafe {
            core::mem::transmute::<unsafe extern "C-unwind" fn(*mut c_void, *mut MDataInf), _>(
                panic_plain,
            )
        };
        let plain_tid = spawn_blocking(plain_fn, ptr::null_mut());
        let waiter = thread::spawn(move || {
            let mut out = MDataInf::zeroed();
            let done = block_on(plain_tid, &mut out);
            (done, out.dt_data_type)
        });
        let (done, out_dt) = waiter.join().expect("waiter thread joined");
        assert!(done);
        assert_eq!(out_dt, SDT_NULL);
        let mut err = ErrorInfoData::zeroed();
        assert!(take_error(plain_tid, &mut err));
        assert_eq!({ err.code }, -1);
        let msg = unsafe { CStr::from_ptr(err.msg).to_str().unwrap() };
        let src = unsafe { CStr::from_ptr(err.source).to_str().unwrap() };
        assert!(msg.contains("plain worker boom"), "unexpected msg: {msg}");
        assert_eq!(src, "async_rt::blocking_worker");
        core_app::krnl_free(err.msg as *mut c_void);
        core_app::krnl_free(err.source as *mut c_void);
        core_app::krnl_free(err.trace as *mut c_void);
        release_task(plain_tid);

        // 2. Fallible blocking worker panic wakes waiter thread with error.
        let fallible_fn: PfnBlockingFallibleThunk = unsafe {
            core::mem::transmute::<
                unsafe extern "C-unwind" fn(*mut c_void, *mut MDataInf, *mut ErrorInfoData),
                _,
            >(panic_fallible)
        };
        let fallible_tid = spawn_blocking_fallible(fallible_fn, ptr::null_mut());
        let waiter = thread::spawn(move || {
            let mut out = MDataInf::zeroed();
            let done = block_on(fallible_tid, &mut out);
            (done, out.dt_data_type)
        });
        let (done, out_dt) = waiter.join().expect("waiter thread joined");
        assert!(done);
        assert_eq!(out_dt, SDT_NULL);
        let mut ferr = ErrorInfoData::zeroed();
        assert!(take_error(fallible_tid, &mut ferr));
        assert_eq!({ ferr.code }, -1);
        let fmsg = unsafe { CStr::from_ptr(ferr.msg).to_str().unwrap() };
        let fsrc = unsafe { CStr::from_ptr(ferr.source).to_str().unwrap() };
        assert!(fmsg.contains("fallible worker boom"), "unexpected msg: {fmsg}");
        assert_eq!(fsrc, "async_rt::blocking_worker");
        core_app::krnl_free(ferr.msg as *mut c_void);
        core_app::krnl_free(ferr.source as *mut c_void);
        core_app::krnl_free(ferr.trace as *mut c_void);
        release_task(fallible_tid);

        // 3. Blocking worker pool remains healthy after panics.
        let ok_tid = spawn_blocking(healthy_plain, ptr::null_mut());
        let mut ok_out = MDataInf::zeroed();
        assert!(block_on(ok_tid, &mut ok_out));
        assert_eq!({ ok_out.dt_data_type }, SDT_INT);
        assert_eq!(unsafe { ok_out.value.int_val }, 77);
        let mut no_err = ErrorInfoData::zeroed();
        assert!(!take_error(ok_tid, &mut no_err));
        release_task(ok_tid);
    }

    #[test]
    fn coro_worker_panic_completes_owned_task_and_keeps_pool_alive() {
        unsafe extern "C-unwind" fn panic_coro(_hdl: *mut c_void) {
            panic!("coro worker boom");
        }
        unsafe extern "C" fn complete_coro(hdl: *mut c_void) {
            let tid = hdl as usize as i64;
            let mut v = MDataInf::zeroed();
            v.dt_data_type = SDT_INT;
            v.value.int_val = 123;
            complete_mdata(tid, &v);
        }

        // Owned coro task panic completes with error and wakes waiters.
        let panic_fn: PfnCoroResume = unsafe {
            core::mem::transmute::<unsafe extern "C-unwind" fn(*mut c_void), _>(panic_coro)
        };
        let tid = create_task();
        spawn_coro_for_task(tid, panic_fn, ptr::null_mut());
        let mut out = MDataInf::zeroed();
        assert!(block_on(tid, &mut out));
        assert_eq!({ out.dt_data_type }, SDT_NULL);
        let mut err = ErrorInfoData::zeroed();
        assert!(take_error(tid, &mut err));
        assert_eq!({ err.code }, -1);
        let msg = unsafe { CStr::from_ptr(err.msg).to_str().unwrap() };
        assert!(msg.contains("coro worker boom"), "unexpected msg: {msg}");
        core_app::krnl_free(err.msg as *mut c_void);
        core_app::krnl_free(err.source as *mut c_void);
        core_app::krnl_free(err.trace as *mut c_void);
        release_task(tid);

        // Unowned coro panic does not kill the coroutine worker pool.
        spawn_coro(panic_fn, ptr::null_mut());
        let ok_tid = create_task();
        spawn_coro(complete_coro, ok_tid as usize as *mut c_void);
        let mut ok_out = MDataInf::zeroed();
        assert!(block_on(ok_tid, &mut ok_out));
        assert_eq!({ ok_out.dt_data_type }, SDT_INT);
        assert_eq!(unsafe { ok_out.value.int_val }, 123);
        release_task(ok_tid);
    }
}
