//! Startup `@订阅频道` hook registration, Pub/Sub dispatch, concurrent pool reuse, and copy tests.

use core::ffi::{c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::ffi::CString;
use std::sync::atomic::Ordering;
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

use edk::abi::*;

use crate::mock_server::MockRedisServer;
use crate::{client, commands, pubsub, runtime};

use super::mock_host::{
    finish_task, init_mock_host, make_ptr_arg, make_text_arg, mock_create_task, RELEASED_TASK_COUNT,
};

// ========================================================================
// Test 8: `_Redis钩子注册` + `启动自动订阅` + `PUBLISH` -> `AttrHookRegistration::invoke`
// ========================================================================

static RECEIVED_EVENTS: OnceLock<Mutex<Vec<(String, String, String)>>> = OnceLock::new();

fn received_events() -> &'static Mutex<Vec<(String, String, String)>> {
    RECEIVED_EVENTS.get_or_init(|| Mutex::new(Vec::new()))
}

unsafe extern "C" fn sync_order_handler(
    argc: i32,
    args: *const MDataInf,
    _out_ret: *mut MDataInf,
    _out_err: *mut c_void,
) -> i32 {
    if argc != 2 || args.is_null() {
        return -1;
    }
    let s0 = ptr::read_unaligned(args);
    let s1 = ptr::read_unaligned(args.add(1));
    let ch = CStr::from_ptr(s0.value.text_ptr).to_string_lossy().into_owned();
    let msg = CStr::from_ptr(s1.value.text_ptr).to_string_lossy().into_owned();
    received_events()
        .lock()
        .unwrap()
        .push(("sync".to_string(), ch, msg));
    0
}

unsafe extern "C" fn async_metrics_handler(
    argc: i32,
    args: *const MDataInf,
    out_ret: *mut MDataInf,
    _out_err: *mut c_void,
) -> i32 {
    if argc != 2 || args.is_null() {
        return -1;
    }
    let s0 = ptr::read_unaligned(args);
    let s1 = ptr::read_unaligned(args.add(1));
    let ch = CStr::from_ptr(s0.value.text_ptr).to_string_lossy().into_owned();
    let msg = CStr::from_ptr(s1.value.text_ptr).to_string_lossy().into_owned();

    let tid = mock_create_task();
    runtime::tokio_handle().spawn(async move {
        tokio::time::sleep(Duration::from_millis(15)).await;
        received_events()
            .lock()
            .unwrap()
            .push(("async".to_string(), ch, msg));
        finish_task(tid, |_| {});
    });

    if !out_ret.is_null() {
        let mut r = MDataInf::zeroed();
        r.dt_data_type = SDT_INT64;
        r.value.int64_val = tid;
        ptr::write_unaligned(out_ret, r);
    }
    0
}

static PUBSUB_PARAMS: [AttrHookParamDesc; 2] = [
    AttrHookParamDesc {
        name_utf8: c"频道".as_ptr(),
        struct_desc: ptr::null(),
        attrs: ptr::null(),
        type_id: SDT_TEXT,
        attr_count: 0,
    },
    AttrHookParamDesc {
        name_utf8: c"消息".as_ptr(),
        struct_desc: ptr::null(),
        attrs: ptr::null(),
        type_id: SDT_TEXT,
        attr_count: 0,
    },
];

static REG_EXACT_SYNC: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"订阅频道".as_ptr(),
    attr_value_utf8: c"\"order:created\"".as_ptr(),
    owner_name_utf8: c"订单服务".as_ptr(),
    target_name_utf8: c"处理新订单".as_ptr(),
    owner_attrs: ptr::null(),
    target_attrs: ptr::null(),
    params: PUBSUB_PARAMS.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(sync_order_handler),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::NONE,
    target_id: 0x0400_1001,
    owner_attr_count: 0,
    target_attr_count: 0,
    param_count: 2,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

static REG_PATTERN_ASYNC: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"订阅频道".as_ptr(),
    attr_value_utf8: c"\"metrics.*\"".as_ptr(),
    owner_name_utf8: c"监控服务".as_ptr(),
    target_name_utf8: c"异步指标采集".as_ptr(),
    owner_attrs: ptr::null(),
    target_attrs: ptr::null(),
    params: PUBSUB_PARAMS.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(async_metrics_handler),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
    target_id: 0x0400_1002,
    owner_attr_count: 0,
    target_attr_count: 0,
    param_count: 2,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

#[test]
fn startup_hook_register_auto_subscribe_and_pubsub_dispatch_end_to_end() {
    init_mock_host();
    pubsub::clear_routes_for_test();
    received_events().lock().unwrap().clear();
    let released_before = RELEASED_TASK_COUNT.load(Ordering::SeqCst);

    let srv = MockRedisServer::start(None, None);
    let mut ret = MDataInf::zeroed();

    unsafe {
        // 1. Simulate easycl `@easy_register_attr_hooks` calling `_Redis钩子注册` (slot 54)
        let mut r1 = make_ptr_arg(&REG_EXACT_SYNC as *const AttrHookRegistration as usize);
        (commands::COMMANDS[commands::HOOK_REGISTER_CMD_SLOT as usize].func)(&mut ret, 1, &mut r1);
        assert_eq!({ ret.value.int_val }, 1);

        let mut r2 = make_ptr_arg(&REG_PATTERN_ASYNC as *const AttrHookRegistration as usize);
        (commands::COMMANDS[commands::HOOK_REGISTER_CMD_SLOT as usize].func)(&mut ret, 1, &mut r2);
        assert_eq!({ ret.value.int_val }, 2);

        // 2. Create & connect Redis客户端
        let mut cli_obj_slot: *mut c_void = ptr::null_mut();
        let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = DT_IS_VAR | local_type(0);
        self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
        let url_cs = CString::new(srv.url()).unwrap();
        let mut cargs = [self_arg, make_text_arg(&url_cs)];
        (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 3. Start auto-subscribe (slot 46) & verify count (slot 48)
        (commands::COMMANDS[46].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[48].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.int_val }, 2);

        // 4. Publish exact channel & wildcard pattern channel (slot 44)
        let ch1 = CString::new("order:created").unwrap();
        let m1 = CString::new("{\"order_id\":9001}").unwrap();
        let mut p1 = [self_arg, make_text_arg(&ch1), make_text_arg(&m1)];
        (commands::COMMANDS[44].func)(&mut ret, 3, p1.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        let ch2 = CString::new("metrics.cpu").unwrap();
        let m2 = CString::new("72.5%").unwrap();
        let mut p2 = [self_arg, make_text_arg(&ch2), make_text_arg(&m2)];
        (commands::COMMANDS[44].func)(&mut ret, 3, p2.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 1);

        // 5. Wait for both sync & async hook callbacks to fire
        let deadline = Instant::now() + Duration::from_secs(3);
        while Instant::now() < deadline {
            if received_events().lock().unwrap().len() >= 2
                && RELEASED_TASK_COUNT.load(Ordering::SeqCst) > released_before
            {
                break;
            }
            std::thread::sleep(Duration::from_millis(10));
        }

        let evs = received_events().lock().unwrap().clone();
        assert_eq!(evs.len(), 2, "expected both sync and async hook callbacks, got {evs:?}");
        assert!(evs.contains(&(
            "sync".to_string(),
            "order:created".to_string(),
            "{\"order_id\":9001}".to_string()
        )));
        assert!(evs.contains(&(
            "async".to_string(),
            "metrics.cpu".to_string(),
            "72.5%".to_string()
        )));
        assert!(
            RELEASED_TASK_COUNT.load(Ordering::SeqCst) > released_before,
            "async handler task_id should be released via AsyncVTable::release_task"
        );

        // 6. Stop auto-subscribe (slot 47) & destroy client (slot 1)
        (commands::COMMANDS[47].func)(&mut ret, 1, &mut self_arg);
        (commands::COMMANDS[48].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.int_val }, 0);
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
    }

    pubsub::clear_routes_for_test();
}

// ========================================================================
// Test 9: Concurrent Pool Reuse (Semaphore Cap) + ACL Auth + OBJECT_COPY
// ========================================================================

#[test]
fn concurrent_pool_reuse_acl_auth_and_copy_lifecycle() {
    init_mock_host();
    let srv = MockRedisServer::start(Some("alice"), Some("topsecret"));
    let cli = std::sync::Arc::new(client::RedisClientInner::new());

    // Wrong ACL user fails
    assert!(!cli.connect_sync(
        &format!("redis://bob:topsecret@127.0.0.1:{}", srv.port),
        Some(3),
        Some(3000)
    ));
    // Correct ACL user:pass succeeds
    assert!(cli.connect_sync(
        &format!("redis://alice:topsecret@127.0.0.1:{}/1", srv.port),
        Some(3),
        Some(3000)
    ));

    let conns_after_auth = srv.connections_accepted(); // 1 failed + 1 ok = 2
    let mut handles = Vec::new();
    for t in 0..6 {
        let c = std::sync::Arc::clone(&cli);
        handles.push(std::thread::spawn(move || {
            for i in 0..10 {
                let k = format!("worker:{t}:{i}");
                assert!(c.set_text(&k, &format!("v{i}"), None));
                assert_eq!(c.get_text(&k, ""), format!("v{i}"));
                c.incr_by("global:counter", 1);
            }
        }));
    }
    for h in handles {
        h.join().unwrap();
    }
    assert_eq!(cli.get_text("global:counter", ""), "60");
    // Additional dialed connections must never exceed pool_size - 1 (2)
    assert!(
        srv.connections_accepted() <= conns_after_auth + 2,
        "pool exceeded cap: accepted={} vs initial={}",
        srv.connections_accepted(),
        conns_after_auth
    );

    // Verify EDK OBJECT_COPY shares underlying Arc without double-free
    let mut slot_a: *mut c_void = ptr::null_mut();
    let mut ptr_a: *mut c_void = (&mut slot_a as *mut *mut c_void) as *mut c_void;
    let mut arg_a = MDataInf::zeroed();
    arg_a.dt_data_type = DT_IS_VAR | local_type(0);
    arg_a.value.pp_compound_data = &mut ptr_a as *mut *mut c_void;

    let mut slot_b: *mut c_void = ptr::null_mut();
    let mut ptr_b: *mut c_void = (&mut slot_b as *mut *mut c_void) as *mut c_void;
    let mut arg_b = MDataInf::zeroed();
    arg_b.dt_data_type = DT_IS_VAR | local_type(0);
    arg_b.value.pp_compound_data = &mut ptr_b as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut arg_a);
        let url_cs = CString::new(format!("redis://alice:topsecret@127.0.0.1:{}/1", srv.port)).unwrap();
        let mut cargs = [arg_a, make_text_arg(&url_cs)];
        (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Simulate shallow memcpy before OBJECT_COPY (slot_b = slot_a)
        slot_b = slot_a;
        let mut copy_args = [arg_b, arg_a];
        (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_eq!(slot_a, slot_b);

        // Destroy A; B must still work seamlessly!
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_a);
        assert!(slot_a.is_null());
        (commands::COMMANDS[7].func)(&mut ret, 1, &mut arg_b);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_b);
        assert!(slot_b.is_null());
    }
}

