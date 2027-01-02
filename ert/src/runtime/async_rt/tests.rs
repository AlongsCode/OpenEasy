use core::sync::atomic::{AtomicU32, Ordering};
use std::thread;
use std::time::{Duration, Instant};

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
