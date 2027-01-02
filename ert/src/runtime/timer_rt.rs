//! Zero-dependency cross-platform timer runtime for `ert`.
//! Supports two orthogonal scheduling tracks on Windows / Linux / Android:
//! 1. **Declarative `@定时执行(毫秒)` tasks**: registered at startup via `_定时运行`
//!    (keyed by the user's subprogram pointer so `停止定时任务(&子程序)` and
//!    `置定时任务周期(&子程序, 周期)` control them dynamically at runtime).
//! 2. **Non-UI core `定时器` (`Timer`) objects**: RAII reference-counted handles usable
//!    in global, assembly, local, or class-member scope (automatically stopped when
//!    the last reference drops).
//! Thread-safety & UI integration:
//!   is registered and a timer is not marked `BACKGROUND`, due ticks are marshaled
//!   onto the UI thread via `UiTimerHostVTable::post_ex` (with paired `exec` and
//!   `release` callbacks so queued ticks never leak on window close).
//!   lazy cross-platform worker pool, keeping the monotonic timer wheel thread
//!   non-blocking and non-reentrant per timer (`in_flight` atomic guard).

use core::cmp::Reverse;
use core::ffi::c_void;
use std::collections::{BinaryHeap, HashMap, VecDeque};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Condvar, Mutex, OnceLock};
use std::thread;
use std::time::{Duration, Instant};

use edk::abi::{UiTimerHostVTable, UI_TIMER_HOST_ABI_VERSION};

use crate::runtime::ffi_guard::{guard_or, guard_void};

/// Timer runs once after `interval_ms` and automatically stops.
pub const TIMER_FLAG_ONESHOT: u32 = 1 << 0;
/// Timer always executes on the background worker pool (never marshaled to UI thread).
pub const TIMER_FLAG_BACKGROUND: u32 = 1 << 1;
/// Timer waits until a UI host registers (`NAS_REGISTER_UI_TIMER_HOST`) before firing,
/// and automatically stops when the UI host unregisters (used for UI `@定时执行`).
pub const TIMER_FLAG_REQUIRE_UI: u32 = 1 << 2;

#[derive(Copy, Clone)]
pub enum TimerCallback {
    /// Compiler-generated C-ABI thunk for `@定时执行`: returns 0 (`假`) to auto-stop, non-zero to continue.
    AutoThunk(unsafe extern "C" fn() -> i32),
    /// User Easy Language 0-arg subprogram pointer (`&子程序`) passed to `定时器.启动` / `单次启动`.
    UserSub(unsafe extern "system" fn()),
}

#[derive(Copy, Clone, Eq, PartialEq, Ord, PartialOrd)]
struct HeapEntry {
    deadline: Instant,
    id: usize,
    generation: u64,
}

struct TimerSlot {
    id: usize,
    /// Number of `定时器` object boxes referencing this handle (`0` for declarative `@定时执行`).
    ref_count: usize,
    active: bool,
    waiting_for_ui: bool,
    oneshot: bool,
    background: bool,
    require_ui: bool,
    interval_ms: u64,
    generation: u64,
    callback: Option<TimerCallback>,
    in_flight: Arc<AtomicBool>,
}

struct SchedulerState {
    next_id: usize,
    slots: HashMap<usize, TimerSlot>,
    auto_keys: HashMap<usize, usize>, // sub_addr -> timer_id
    heap: BinaryHeap<Reverse<HeapEntry>>,
    ui_host: Option<UiTimerHostVTable>,
    wheel_started: bool,
}

struct Scheduler {
    state: Mutex<SchedulerState>,
    cv: Condvar,
}

static SCHEDULER: OnceLock<Scheduler> = OnceLock::new();

fn scheduler() -> &'static Scheduler {
    SCHEDULER.get_or_init(|| {
        crate::runtime::core_app::register_early_teardown(shutdown_all);
        Scheduler {
            state: Mutex::new(SchedulerState {
                next_id: 1,
                slots: HashMap::new(),
                auto_keys: HashMap::new(),
                heap: BinaryHeap::new(),
                ui_host: None,
                wheel_started: false,
            }),
            cv: Condvar::new(),
        }
    })
}

// Lazy Background Worker Pool (for console / server / @异步 / background timers)

struct BgJob {
    id: usize,
    generation: u64,
    callback: TimerCallback,
    oneshot: bool,
    in_flight: Arc<AtomicBool>,
}

struct WorkerPool {
    queue: Mutex<VecDeque<BgJob>>,
    cv: Condvar,
}

static WORKER_POOL: OnceLock<WorkerPool> = OnceLock::new();

fn worker_pool() -> &'static WorkerPool {
    WORKER_POOL.get_or_init(|| {
        let pool = WorkerPool {
            queue: Mutex::new(VecDeque::new()),
            cv: Condvar::new(),
        };
        let threads = thread::available_parallelism()
            .map(|n| n.get().clamp(2, 4))
            .unwrap_or(2);
        for idx in 0..threads {
            let _ = thread::Builder::new()
                .name(format!("easy-timer-worker-{idx}"))
                .spawn(|| worker_loop());
        }
        pool
    })
}

fn worker_loop() {
    let pool = worker_pool();
    loop {
        let job = {
            let mut q = pool.queue.lock().unwrap_or_else(|e| e.into_inner());
            loop {
                if let Some(job) = q.pop_front() {
                    break job;
                }
                q = pool.cv.wait(q).unwrap_or_else(|e| e.into_inner());
            }
        };
        guard_void(|| {
            execute_tick(job.id, job.generation, job.callback, job.oneshot, &job.in_flight);
        });
    }
}

fn enqueue_bg_job(job: BgJob) {
    let pool = worker_pool();
    {
        let mut q = pool.queue.lock().unwrap_or_else(|e| e.into_inner());
        q.push_back(job);
    }
    pool.cv.notify_one();
}

// UI-Thread Tick Marshaling (Zero-Leak via paired exec + release callbacks)

struct UiTickPayload {
    id: usize,
    generation: u64,
    callback: TimerCallback,
    oneshot: bool,
    in_flight: Arc<AtomicBool>,
    executed: AtomicBool,
}

unsafe extern "C" fn ui_tick_exec(raw: *mut c_void) {
    guard_void(|| {
        if raw.is_null() {
            return;
        }
        let payload = &*(raw as *const UiTickPayload);
        payload.executed.store(true, Ordering::Release);
        execute_tick(
            payload.id,
            payload.generation,
            payload.callback,
            payload.oneshot,
            &payload.in_flight,
        );
    });
}

unsafe extern "C" fn ui_tick_release(raw: *mut c_void) {
    guard_void(|| {
        if raw.is_null() {
            return;
        }
        let payload = Box::from_raw(raw as *mut UiTickPayload);
        if !payload.executed.load(Ordering::Acquire) {
            payload.in_flight.store(false, Ordering::Release);
        }
    });
}

// Shared Tick Execution & Non-Reentrant Guard

fn is_still_live(id: usize, generation: u64) -> bool {
    let sched = scheduler();
    let st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
    matches!(
        st.slots.get(&id),
        Some(slot) if slot.active && slot.generation == generation
    )
}

fn finish_tick_stop_if_needed(id: usize, generation: u64, should_stop: bool) {
    if !should_stop {
        return;
    }
    let sched = scheduler();
    let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(slot) = st.slots.get_mut(&id) {
        if slot.generation == generation {
            slot.active = false;
            slot.waiting_for_ui = false;
            slot.generation = slot.generation.wrapping_add(1);
        }
    }
}

fn execute_tick(
    id: usize,
    generation: u64,
    callback: TimerCallback,
    oneshot: bool,
    in_flight: &AtomicBool,
) {
    struct InFlightReset<'a>(&'a AtomicBool);
    impl Drop for InFlightReset<'_> {
        fn drop(&mut self) {
            self.0.store(false, Ordering::Release);
        }
    }
    let _reset = InFlightReset(in_flight);

    if !is_still_live(id, generation) {
        return;
    }

    let keep_running = match callback {
        TimerCallback::AutoThunk(f) => unsafe { f() != 0 },
        TimerCallback::UserSub(f) => {
            unsafe { f() };
            true
        }
    };

    if oneshot || !keep_running {
        finish_tick_stop_if_needed(id, generation, true);
    }
}

// Monotonic Timer Wheel Thread

fn ensure_wheel_started(st: &mut SchedulerState) {
    if st.wheel_started {
        return;
    }
    st.wheel_started = true;
    let _ = thread::Builder::new()
        .name("easy-timer-wheel".to_owned())
        .spawn(wheel_loop);
}

enum DispatchPlan {
    Ui(UiTimerHostVTable, Box<UiTickPayload>),
    Bg(BgJob),
}

fn wheel_loop() {
    let sched = scheduler();
    loop {
        let mut to_dispatch: Vec<DispatchPlan> = Vec::new();
        {
            let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
            loop {
                let Some(Reverse(top)) = st.heap.peek().copied() else {
                    st = sched.cv.wait(st).unwrap_or_else(|e| e.into_inner());
                    continue;
                };
                let now = Instant::now();
                if top.deadline > now {
                    let wait = top.deadline.saturating_duration_since(now);
                    let (guard, _) = sched.cv.wait_timeout(st, wait).unwrap_or_else(|e| e.into_inner());
                    st = guard;
                    continue;
                }
                // Drain all currently due entries.
                let ui_host = st.ui_host;
                while let Some(Reverse(entry)) = st.heap.peek().copied() {
                    if entry.deadline > now {
                        break;
                    }
                    st.heap.pop();

                    let Some(slot) = st.slots.get_mut(&entry.id) else {
                        continue;
                    };
                    if !slot.active || slot.waiting_for_ui || slot.generation != entry.generation {
                        continue;
                    }
                    let Some(cb) = slot.callback else {
                        slot.active = false;
                        continue;
                    };

                    // Re-arm periodic timers before dispatch (skip missed intervals cleanly, no burst).
                    let rearm_opt = if !slot.oneshot {
                        let iv = Duration::from_millis(slot.interval_ms.max(1));
                        let mut next = entry.deadline + iv;
                        if next <= now {
                            next = now + iv;
                        }
                        Some(HeapEntry {
                            deadline: next,
                            id: slot.id,
                            generation: slot.generation,
                        })
                    } else {
                        None
                    };

                    let slot_id = slot.id;
                    let slot_gen = slot.generation;
                    let slot_oneshot = slot.oneshot;
                    let slot_bg = slot.background;
                    let slot_req_ui = slot.require_ui;
                    let slot_in_flight = Arc::clone(&slot.in_flight);

                    if let Some(rearm) = rearm_opt {
                        st.heap.push(Reverse(rearm));
                    }

                    // Non-reentrant per-timer guard: skip overlapping tick if previous tick is still running/queued.
                    if slot_in_flight.swap(true, Ordering::AcqRel) {
                        continue;
                    }

                    let ui_target = if !slot_bg { ui_host } else { None };
                    if slot_req_ui && ui_target.is_none() {
                        slot_in_flight.store(false, Ordering::Release);
                        continue;
                    }

                    if let Some(host) = ui_target {
                        let payload = Box::new(UiTickPayload {
                            id: slot_id,
                            generation: slot_gen,
                            callback: cb,
                            oneshot: slot_oneshot,
                            in_flight: slot_in_flight,
                            executed: AtomicBool::new(false),
                        });
                        to_dispatch.push(DispatchPlan::Ui(host, payload));
                    } else {
                        to_dispatch.push(DispatchPlan::Bg(BgJob {
                            id: slot_id,
                            generation: slot_gen,
                            callback: cb,
                            oneshot: slot_oneshot,
                            in_flight: slot_in_flight,
                        }));
                    }
                }
                if !to_dispatch.is_empty() {
                    break;
                }
            }
        }

        // Dispatch outside scheduler lock to prevent any lock-order inversion.
        for plan in to_dispatch {
            match plan {
                DispatchPlan::Ui(host, payload) => {
                    let raw = Box::into_raw(payload);
                    let accepted = unsafe { (host.post_ex)(ui_tick_exec, ui_tick_release, raw as *mut c_void) };
                    if accepted == 0 {
                        // Host rejected (shutting down); reclaim box & clear in_flight immediately.
                        unsafe {
                            let boxed = Box::from_raw(raw);
                            boxed.in_flight.store(false, Ordering::Release);
                        }
                    }
                }
                DispatchPlan::Bg(job) => {
                    enqueue_bg_job(job);
                }
            }
        }
    }
}

// Public Runtime API (UI Host Registration, Declarative & Object Timers)

/// Route callbacks from Android listeners through the same host as UI timers.
/// On success the host owns ctx until release; rejection leaves it with the caller.
/// Never call out under the scheduler lock, even during activity teardown.
#[cfg(target_os = "android")]
#[unsafe(no_mangle)]
pub unsafe extern "C" fn easy_android_post(
    run: edk::abi::PfnUiTimerCallback,
    release: edk::abi::PfnUiTimerCallback,
    ctx: *mut c_void,
) -> i32 {
    guard_or(0, || {
        let Some(sched) = SCHEDULER.get() else { return 0 };
        let host = sched.state.lock().unwrap_or_else(|e| e.into_inner()).ui_host;
        match host {
            Some(host) => unsafe { (host.post_ex)(run, release, ctx) },
            None => 0,
        }
    })
}

/// Registers (`Some(vtable)`) or unregisters (`None`) the active UI-thread dispatcher.
/// Called via `NotifySys::NAS_REGISTER_UI_TIMER_HOST (1052)`.
pub fn set_ui_timer_host(vtable_ptr: *const UiTimerHostVTable) -> bool {
    guard_or(false, || {
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        if vtable_ptr.is_null() {
            st.ui_host = None;
            // Stop UI-bound timers cleanly so none can fire after the window closes.
            for slot in st.slots.values_mut() {
                if slot.active && (slot.require_ui || !slot.background) {
                    slot.active = false;
                    slot.waiting_for_ui = false;
                    slot.generation = slot.generation.wrapping_add(1);
                }
            }
            sched.cv.notify_all();
            return true;
        }

        let vt = unsafe { *vtable_ptr };
        if vt.abi_version != UI_TIMER_HOST_ABI_VERSION
            || (vt.struct_size as usize) < core::mem::size_of::<UiTimerHostVTable>()
        {
            return false;
        }

        st.ui_host = Some(vt);
        let now = Instant::now();
        let mut to_push = Vec::new();
        for slot in st.slots.values_mut() {
            if slot.active && slot.waiting_for_ui {
                slot.waiting_for_ui = false;
                let deadline = now + Duration::from_millis(slot.interval_ms.max(1));
                to_push.push(HeapEntry {
                    deadline,
                    id: slot.id,
                    generation: slot.generation,
                });
            }
        }
        if !to_push.is_empty() {
            ensure_wheel_started(&mut st);
            for e in to_push {
                st.heap.push(Reverse(e));
            }
            sched.cv.notify_all();
        }
        true
    })
}

/// Registers and starts a declarative `@定时执行` task (Track 1).
pub fn register_auto_timer(
    interval_ms: i64,
    flags: u32,
    thunk: unsafe extern "C" fn() -> i32,
    key: usize,
) -> usize {
    guard_or(0, || {
        if interval_ms <= 0 {
            return 0;
        }
        let iv = interval_ms as u64;
        let oneshot = (flags & TIMER_FLAG_ONESHOT) != 0;
        let background = (flags & TIMER_FLAG_BACKGROUND) != 0;
        let require_ui = (flags & TIMER_FLAG_REQUIRE_UI) != 0 && !background;

        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());

        let id = if key != 0 {
            if let Some(&existing) = st.auto_keys.get(&key) {
                existing
            } else {
                let new_id = st.next_id;
                st.next_id = st.next_id.wrapping_add(1).max(1);
                st.auto_keys.insert(key, new_id);
                new_id
            }
        } else {
            let new_id = st.next_id;
            st.next_id = st.next_id.wrapping_add(1).max(1);
            new_id
        };

        let waiting_for_ui = require_ui && st.ui_host.is_none();
        let next_gen = st
            .slots
            .get(&id)
            .map(|s| s.generation.wrapping_add(1))
            .unwrap_or(1);

        let slot = TimerSlot {
            id,
            ref_count: 0,
            active: true,
            waiting_for_ui,
            oneshot,
            background,
            require_ui,
            interval_ms: iv,
            generation: next_gen,
            callback: Some(TimerCallback::AutoThunk(thunk)),
            in_flight: Arc::new(AtomicBool::new(false)),
        };
        st.slots.insert(id, slot);

        if !waiting_for_ui {
            ensure_wheel_started(&mut st);
            st.heap.push(Reverse(HeapEntry {
                deadline: Instant::now() + Duration::from_millis(iv.max(1)),
                id,
                generation: next_gen,
            }));
            sched.cv.notify_all();
        }
        id
    })
}

/// Stops a declarative `@定时执行` task by its subprogram address (`&子程序`).
pub fn stop_auto_timer_by_key(key: usize) -> bool {
    guard_or(false, || {
        if key == 0 {
            return false;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let Some(&id) = st.auto_keys.get(&key) else {
            return false;
        };
        let Some(slot) = st.slots.get_mut(&id) else {
            return false;
        };
        let was_active = slot.active;
        slot.active = false;
        slot.waiting_for_ui = false;
        slot.generation = slot.generation.wrapping_add(1);
        sched.cv.notify_all();
        was_active
    })
}

/// Updates the interval (in ms) of a declarative `@定时执行` task by `&子程序`.
/// Setting `interval_ms <= 0` stops the task; setting `> 0` restarts it if previously stopped.
pub fn set_auto_timer_interval_by_key(key: usize, interval_ms: i64) -> bool {
    guard_or(false, || {
        if key == 0 {
            return false;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let Some(&id) = st.auto_keys.get(&key) else {
            return false;
        };
        let has_ui = st.ui_host.is_some();
        let mut push_entry = None;
        {
            let Some(slot) = st.slots.get_mut(&id) else {
                return false;
            };
            if interval_ms <= 0 {
                slot.active = false;
                slot.waiting_for_ui = false;
                slot.generation = slot.generation.wrapping_add(1);
            } else {
                let iv = interval_ms as u64;
                slot.interval_ms = iv;
                slot.active = true;
                slot.generation = slot.generation.wrapping_add(1);
                if slot.require_ui && !has_ui {
                    slot.waiting_for_ui = true;
                } else {
                    slot.waiting_for_ui = false;
                    push_entry = Some(HeapEntry {
                        deadline: Instant::now() + Duration::from_millis(iv.max(1)),
                        id: slot.id,
                        generation: slot.generation,
                    });
                }
            }
        }
        if let Some(e) = push_entry {
            ensure_wheel_started(&mut st);
            st.heap.push(Reverse(e));
        }
        sched.cv.notify_all();
        true
    })
}

// Track 2: Reference-Counted `定时器` (`Timer`) Object Handles

fn ensure_object_slot_locked(st: &mut SchedulerState, handle: usize) -> usize {
    if handle != 0 && st.slots.contains_key(&handle) {
        return handle;
    }
    let id = st.next_id;
    st.next_id = st.next_id.wrapping_add(1).max(1);
    st.slots.insert(
        id,
        TimerSlot {
            id,
            ref_count: 1,
            active: false,
            waiting_for_ui: false,
            oneshot: false,
            background: false,
            require_ui: false,
            interval_ms: 0,
            generation: 1,
            callback: None,
            in_flight: Arc::new(AtomicBool::new(false)),
        },
    );
    id
}

pub fn obj_retain(handle: usize) -> usize {
    guard_or(0, || {
        if handle == 0 {
            return 0;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(slot) = st.slots.get_mut(&handle) {
            slot.ref_count = slot.ref_count.saturating_add(1);
            handle
        } else {
            0
        }
    })
}

pub fn obj_release(handle: usize) {
    guard_void(|| {
        if handle == 0 {
            return;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let remove = if let Some(slot) = st.slots.get_mut(&handle) {
            slot.ref_count = slot.ref_count.saturating_sub(1);
            if slot.ref_count == 0 {
                slot.active = false;
                slot.waiting_for_ui = false;
                slot.generation = slot.generation.wrapping_add(1);
                true
            } else {
                false
            }
        } else {
            false
        };
        if remove {
            st.slots.remove(&handle);
            sched.cv.notify_all();
        }
    });
}

pub fn obj_start(
    handle_slot: &mut usize,
    interval_ms: i64,
    callback_addr: usize,
    oneshot: bool,
    background: bool,
) -> bool {
    guard_or(false, || {
        if interval_ms <= 0 || callback_addr == 0 {
            return false;
        }
        let sub: unsafe extern "system" fn() = unsafe { core::mem::transmute(callback_addr) };
        let iv = interval_ms as u64;

        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let id = ensure_object_slot_locked(&mut st, *handle_slot);
        *handle_slot = id;

        let gen = {
            let Some(slot) = st.slots.get_mut(&id) else {
                return false;
            };
            slot.active = true;
            slot.waiting_for_ui = false;
            slot.oneshot = oneshot;
            slot.background = background;
            slot.require_ui = false;
            slot.interval_ms = iv;
            slot.callback = Some(TimerCallback::UserSub(sub));
            slot.generation = slot.generation.wrapping_add(1);
            slot.generation
        };

        ensure_wheel_started(&mut st);
        st.heap.push(Reverse(HeapEntry {
            deadline: Instant::now() + Duration::from_millis(iv.max(1)),
            id,
            generation: gen,
        }));
        sched.cv.notify_all();
        true
    })
}

pub fn obj_stop(handle: usize) -> bool {
    guard_or(false, || {
        if handle == 0 {
            return false;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let Some(slot) = st.slots.get_mut(&handle) else {
            return false;
        };
        let was_active = slot.active;
        slot.active = false;
        slot.waiting_for_ui = false;
        slot.generation = slot.generation.wrapping_add(1);
        sched.cv.notify_all();
        was_active
    })
}

pub fn obj_set_interval(handle: usize, interval_ms: i64) -> bool {
    guard_or(false, || {
        if handle == 0 {
            return false;
        }
        let sched = scheduler();
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        let mut push_entry = None;
        {
            let Some(slot) = st.slots.get_mut(&handle) else {
                return false;
            };
            if interval_ms <= 0 {
                slot.active = false;
                slot.waiting_for_ui = false;
                slot.interval_ms = 0;
                slot.generation = slot.generation.wrapping_add(1);
            } else {
                let iv = interval_ms as u64;
                slot.interval_ms = iv;
                if slot.active {
                    slot.generation = slot.generation.wrapping_add(1);
                    push_entry = Some(HeapEntry {
                        deadline: Instant::now() + Duration::from_millis(iv.max(1)),
                        id: slot.id,
                        generation: slot.generation,
                    });
                }
            }
        }
        if let Some(e) = push_entry {
            ensure_wheel_started(&mut st);
            st.heap.push(Reverse(e));
        }
        sched.cv.notify_all();
        true
    })
}

pub fn obj_is_running(handle: usize) -> bool {
    guard_or(false, || {
        if handle == 0 {
            return false;
        }
        let sched = scheduler();
        let st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        matches!(st.slots.get(&handle), Some(slot) if slot.active)
    })
}

pub fn obj_get_interval(handle: usize) -> i32 {
    guard_or(0, || {
        if handle == 0 {
            return 0;
        }
        let sched = scheduler();
        let st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        st.slots
            .get(&handle)
            .map(|s| s.interval_ms.min(i32::MAX as u64) as i32)
            .unwrap_or(0)
    })
}

/// Stops and clears all active timers (called during `shutdown_user_program` / `FREE_LIB_DATA`).
/// Keeps the scheduler thread alive and reusable for subsequent test runs in the same process.
pub fn shutdown_all() {
    guard_void(|| {
        let Some(sched) = SCHEDULER.get() else {
            return;
        };
        let mut st = sched.state.lock().unwrap_or_else(|e| e.into_inner());
        st.ui_host = None;
        for slot in st.slots.values_mut() {
            slot.active = false;
            slot.waiting_for_ui = false;
            slot.generation = slot.generation.wrapping_add(1);
        }
        st.slots.clear();
        st.auto_keys.clear();
        st.heap.clear();
        sched.cv.notify_all();
    });
}

#[allow(dead_code)]
static TEST_TICK_COUNT: AtomicUsize = AtomicUsize::new(0);

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicUsize;

    static AUTO_COUNT: AtomicUsize = AtomicUsize::new(0);
    unsafe extern "C" fn auto_stop_after_three() -> i32 {
        let prev = AUTO_COUNT.fetch_add(1, Ordering::AcqRel);
        if prev + 1 >= 3 { 0 } else { 1 }
    }

    static SUB_COUNT: AtomicUsize = AtomicUsize::new(0);
    unsafe extern "system" fn user_sub_inc() {
        SUB_COUNT.fetch_add(1, Ordering::AcqRel);
    }

    static UI_POST_COUNT: AtomicUsize = AtomicUsize::new(0);
    unsafe extern "C" fn mock_ui_post_ex(
        exec: edk::abi::PfnUiTimerCallback,
        release: edk::abi::PfnUiTimerCallback,
        ctx: *mut c_void,
    ) -> edk::abi::Bool {
        UI_POST_COUNT.fetch_add(1, Ordering::AcqRel);
        exec(ctx);
        release(ctx);
        1
    }
    unsafe extern "C" fn mock_is_ui() -> edk::abi::Bool {
        1
    }

    #[test]
    fn auto_timer_self_stops_and_object_timer_raii_works() {
        let _guard = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        shutdown_all();

        // 1. Declarative @定时执行 self-stop when thunk returns 0
        AUTO_COUNT.store(0, Ordering::Release);
        let key = auto_stop_after_three as *const () as usize;
        let id = register_auto_timer(15, 0, auto_stop_after_three, key);
        assert!(id > 0);
        let deadline = Instant::now() + Duration::from_secs(2);
        while AUTO_COUNT.load(Ordering::Acquire) < 3 && Instant::now() < deadline {
            thread::sleep(Duration::from_millis(10));
        }
        assert_eq!(AUTO_COUNT.load(Ordering::Acquire), 3);
        thread::sleep(Duration::from_millis(60));
        assert_eq!(AUTO_COUNT.load(Ordering::Acquire), 3, "timer must stay stopped after returning 0");

        // 2. Object 定时器 start / retain / release RAII auto-stop
        SUB_COUNT.store(0, Ordering::Release);
        let mut h: usize = 0;
        assert!(obj_start(&mut h, 15, user_sub_inc as *const () as usize, false, true));
        assert!(h > 0);
        assert!(obj_is_running(h));
        assert_eq!(obj_get_interval(h), 15);
        let h_copy = obj_retain(h);
        assert_eq!(h_copy, h);
        obj_release(h_copy);
        assert!(obj_is_running(h), "releasing copy must keep original alive");

        let d2 = Instant::now() + Duration::from_secs(2);
        while SUB_COUNT.load(Ordering::Acquire) < 2 && Instant::now() < d2 {
            thread::sleep(Duration::from_millis(10));
        }
        assert!(SUB_COUNT.load(Ordering::Acquire) >= 2);
        obj_release(h);
        let after_drop = SUB_COUNT.load(Ordering::Acquire);
        thread::sleep(Duration::from_millis(60));
        assert!(
            SUB_COUNT.load(Ordering::Acquire) <= after_drop + 1,
            "RAII release must stop timer"
        );

        // 3. UI-required @定时执行 waits until UI host registers, then dispatches via UI host
        AUTO_COUNT.store(0, Ordering::Release);
        UI_POST_COUNT.store(0, Ordering::Release);
        let key2 = (auto_stop_after_three as *const () as usize).wrapping_add(1);
        register_auto_timer(15, TIMER_FLAG_REQUIRE_UI, auto_stop_after_three, key2);
        thread::sleep(Duration::from_millis(50));
        assert_eq!(AUTO_COUNT.load(Ordering::Acquire), 0, "must wait for UI host");

        let vt = UiTimerHostVTable {
            abi_version: UI_TIMER_HOST_ABI_VERSION,
            struct_size: core::mem::size_of::<UiTimerHostVTable>() as u32,
            post_ex: mock_ui_post_ex,
            is_ui_thread: mock_is_ui,
        };
        assert!(set_ui_timer_host(&vt));
        let d3 = Instant::now() + Duration::from_secs(2);
        while AUTO_COUNT.load(Ordering::Acquire) < 3 && Instant::now() < d3 {
            thread::sleep(Duration::from_millis(10));
        }
        assert_eq!(AUTO_COUNT.load(Ordering::Acquire), 3);
        assert!(UI_POST_COUNT.load(Ordering::Acquire) >= 3);
        assert!(set_ui_timer_host(core::ptr::null()));

        shutdown_all();
    }
}
