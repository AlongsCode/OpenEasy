use core::cell::Cell;
use core::cmp::Reverse;
use core::ffi::{c_void, CStr};
use core::ptr;
use std::collections::{BinaryHeap, HashMap, VecDeque};
use std::sync::atomic::{AtomicI64, AtomicU32, AtomicUsize, Ordering};
use std::sync::{Arc, Condvar, Mutex, OnceLock};
use std::thread;
use std::time::{Duration, Instant};

use edk::abi::{
    ErrorInfoData, MDataInf, PfnBlockingFallibleThunk, PfnBlockingThunk, PfnCoroResume,
    PfnTaskCompleteCb, SDT_BOOL,
};

use crate::runtime::core_app;
use super::{clone_text_to_krnl, free_owned_mdata, StoredValue};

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


const TASK_SHARDS: usize = 64;
const MAX_INLINE_CORO_DEPTH: u32 = 8;

thread_local! {
    static ON_CORO_WORKER: Cell<bool> = const { Cell::new(false) };
    static INLINE_CORO_DEPTH: Cell<u32> = const { Cell::new(0) };
}

pub(super) struct AsyncExecutor {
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

pub(super) fn rt() -> &'static AsyncExecutor {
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
                            let mut heap = lock.lock().unwrap_or_else(|e| e.into_inner());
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
                                    let (g, _) = cv
                                        .wait_timeout(heap, wait)
                                        .unwrap_or_else(|e| e.into_inner());
                                    heap = g;
                                } else {
                                    if !expired.is_empty() {
                                        break;
                                    }
                                    heap = cv.wait(heap).unwrap_or_else(|e| e.into_inner());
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

    pub(super) fn enqueue_coro(&'static self, resume_fn: PfnCoroResume, hdl: *mut c_void) {
        self.enqueue_coro_with_task(None, resume_fn, hdl);
    }

    pub(super) fn enqueue_coro_with_task(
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
            let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
            let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
            let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
        let st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
        let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
        let st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
        let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
        while !st.done {
            st = cell.cv.wait(st).unwrap_or_else(|e| e.into_inner());
        }
        unsafe { st.value.write_to_mdata(out_val) };
        true
    }

    pub fn on_complete(&self, task_id: i64, cb: PfnTaskCompleteCb, ctx: *mut c_void) -> bool {
        let Some(cell) = self.get_task(task_id) else {
            return true;
        };
        let mut st = cell.state.lock().unwrap_or_else(|e| e.into_inner());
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
            let mut q = lock.lock().unwrap_or_else(|e| e.into_inner());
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
            let mut q = lock.lock().unwrap_or_else(|e| e.into_inner());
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
            let mut heap = lock.lock().unwrap_or_else(|e| e.into_inner());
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
            crate::runtime::ffi_guard::guard_void(|| {
                if ctx.is_null() {
                    return;
                }
                let arc = Arc::from_raw(ctx as *const JoinState);
                if arc.remaining.fetch_sub(1, Ordering::AcqRel) == 1 {
                    rt().complete_value(arc.parent_id, StoredValue::Scalar(SDT_BOOL, 1));
                }
            });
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
                let mut heap = lock.lock().unwrap_or_else(|e| e.into_inner());
                heap.push(Reverse((deadline, parent_id, true)));
            }
            cv.notify_one();
        }
        parent_id
    }
}
