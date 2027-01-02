use core::ffi::{c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::ffi::CString;
use std::sync::atomic::Ordering;
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

use edk::abi::*;

use crate::{commands, consumer, emq_on_notify, jetstream, types};

use super::mock_host::{
    finish_task, init_mock_host, make_i32_arg, make_ptr_arg, make_text_arg, mock_complete_error,
    mock_create_task, take_ret_json, RELEASED_TASK_COUNT,
};
use super::mock_nats::MockNatsServer;

// ============================================================================
// Declarative `@消费队列` / `@消费组` / `@消费流` Hooks (Sync/Async + Auto ACK/NAK)
// ============================================================================

static HOOK_LOG: OnceLock<Mutex<Vec<(String, String, i64)>>> = OnceLock::new();

fn hook_log() -> &'static Mutex<Vec<(String, String, i64)>> {
    HOOK_LOG.get_or_init(|| Mutex::new(Vec::new()))
}

unsafe extern "C" fn core_text_consumer_thunk(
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
    let subj = CStr::from_ptr(s0.value.text_ptr)
        .to_string_lossy()
        .into_owned();
    let body = CStr::from_ptr(s1.value.text_ptr)
        .to_string_lossy()
        .into_owned();
    hook_log()
        .lock()
        .unwrap()
        .push(("core_sync".into(), format!("{subj}:{body}"), 0));
    0
}

unsafe extern "C" fn js_sync_ok_thunk(
    argc: i32,
    args: *const MDataInf,
    _out_ret: *mut MDataInf,
    _out_err: *mut c_void,
) -> i32 {
    if argc != 1 || args.is_null() {
        return -1;
    }
    let a0 = ptr::read_unaligned(args);
    let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
    hook_log()
        .lock()
        .unwrap()
        .push(("js_sync_ok".into(), msg.text(), msg.sequence()));
    0 // success -> auto +ACK!
}

unsafe extern "C" fn js_sync_fail_thunk(
    argc: i32,
    args: *const MDataInf,
    _out_ret: *mut MDataInf,
    out_err: *mut c_void,
) -> i32 {
    if argc != 1 || args.is_null() {
        return -1;
    }
    let a0 = ptr::read_unaligned(args);
    let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
    hook_log()
        .lock()
        .unwrap()
        .push(("js_sync_fail".into(), msg.text(), msg.sequence()));
    if !out_err.is_null() {
        let mut e = ErrorInfoData::zeroed();
        e.code = 500;
        e.msg = edk::host::clone_text("sync db failure");
        ptr::write_unaligned(out_err as *mut ErrorInfoData, e);
    }
    1 // @可错误 error -> auto -NAK!
}

unsafe extern "C" fn js_async_ok_thunk(
    argc: i32,
    args: *const MDataInf,
    out_ret: *mut MDataInf,
    _out_err: *mut c_void,
) -> i32 {
    if argc != 1 || args.is_null() {
        return -1;
    }
    let a0 = ptr::read_unaligned(args);
    let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
    let tid = mock_create_task();
    types::tokio_handle().spawn(async move {
        tokio::time::sleep(Duration::from_millis(15)).await;
        hook_log()
            .lock()
            .unwrap()
            .push(("js_async_ok".into(), msg.text(), msg.sequence()));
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

unsafe extern "C" fn js_async_fail_thunk(
    argc: i32,
    args: *const MDataInf,
    out_ret: *mut MDataInf,
    _out_err: *mut c_void,
) -> i32 {
    if argc != 1 || args.is_null() {
        return -1;
    }
    let a0 = ptr::read_unaligned(args);
    let msg = types::clone_arc_slot::<jetstream::QueueMessageInner>(&a0).unwrap();
    let tid = mock_create_task();
    types::tokio_handle().spawn(async move {
        tokio::time::sleep(Duration::from_millis(15)).await;
        hook_log()
            .lock()
            .unwrap()
            .push(("js_async_fail".into(), msg.text(), msg.sequence()));
        let emsg = b"async transient error";
        mock_complete_error(tid, 503, emsg.as_ptr(), emsg.len(), ptr::null(), 0);
    });
    if !out_ret.is_null() {
        let mut r = MDataInf::zeroed();
        r.dt_data_type = SDT_INT64;
        r.value.int64_val = tid;
        ptr::write_unaligned(out_ret, r);
    }
    0
}

static TWO_TEXT_PARAMS: [AttrHookParamDesc; 2] = [
    AttrHookParamDesc {
        name_utf8: c"主题".as_ptr(),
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

static ONE_MSG_PARAM: [AttrHookParamDesc; 1] = [AttrHookParamDesc {
    name_utf8: c"消息".as_ptr(),
    struct_desc: ptr::null(),
    attrs: ptr::null(),
    type_id: (2 << 16) | 2, // library data type 队列消息
    attr_count: 0,
}];

static OWNER_GROUP_ATTRS: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费组".as_ptr(),
    value_utf8: c"\"core-workers\"".as_ptr(),
}];

static OWNER_STREAM_ATTRS: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费流".as_ptr(),
    value_utf8: c"\"AUTO_JS\"".as_ptr(),
}];

static TARGET_GROUP_SYNC_OK: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费组".as_ptr(),
    value_utf8: c"\"c_sync_ok\"".as_ptr(),
}];

static TARGET_GROUP_SYNC_FAIL: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费组".as_ptr(),
    value_utf8: c"\"c_sync_fail\"".as_ptr(),
}];

static TARGET_GROUP_ASYNC_OK: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费组".as_ptr(),
    value_utf8: c"\"c_async_ok\"".as_ptr(),
}];

static TARGET_GROUP_ASYNC_FAIL: [ReflectAttrKv; 1] = [ReflectAttrKv {
    name_utf8: c"消费组".as_ptr(),
    value_utf8: c"\"c_async_fail\"".as_ptr(),
}];

static REG_CORE_GROUP: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"消费队列".as_ptr(),
    attr_value_utf8: c"\"events.*\"".as_ptr(),
    owner_name_utf8: c"事件程序集".as_ptr(),
    target_name_utf8: c"处理核心事件".as_ptr(),
    owner_attrs: OWNER_GROUP_ATTRS.as_ptr(),
    target_attrs: ptr::null(),
    params: TWO_TEXT_PARAMS.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(core_text_consumer_thunk),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::NONE,
    target_id: 0x0400_2001,
    owner_attr_count: 1,
    target_attr_count: 0,
    param_count: 2,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

static REG_JS_SYNC_OK: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"消费队列".as_ptr(),
    attr_value_utf8: c"\"js.ok\"".as_ptr(),
    owner_name_utf8: c"订单程序集".as_ptr(),
    target_name_utf8: c"同步成功消费".as_ptr(),
    owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
    target_attrs: TARGET_GROUP_SYNC_OK.as_ptr(),
    params: ONE_MSG_PARAM.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(js_sync_ok_thunk),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::IS_FALLIBLE,
    target_id: 0x0400_2002,
    owner_attr_count: 1,
    target_attr_count: 1,
    param_count: 1,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

static REG_JS_SYNC_FAIL: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"消费队列".as_ptr(),
    attr_value_utf8: c"\"js.fail\"".as_ptr(),
    owner_name_utf8: c"订单程序集".as_ptr(),
    target_name_utf8: c"同步失败消费".as_ptr(),
    owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
    target_attrs: TARGET_GROUP_SYNC_FAIL.as_ptr(),
    params: ONE_MSG_PARAM.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(js_sync_fail_thunk),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::IS_FALLIBLE,
    target_id: 0x0400_2003,
    owner_attr_count: 1,
    target_attr_count: 1,
    param_count: 1,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

static REG_JS_ASYNC_OK: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"消费队列".as_ptr(),
    attr_value_utf8: c"\"js.aok\"".as_ptr(),
    owner_name_utf8: c"订单程序集".as_ptr(),
    target_name_utf8: c"异步成功消费".as_ptr(),
    owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
    target_attrs: TARGET_GROUP_ASYNC_OK.as_ptr(),
    params: ONE_MSG_PARAM.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(js_async_ok_thunk),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
    target_id: 0x0400_2004,
    owner_attr_count: 1,
    target_attr_count: 1,
    param_count: 1,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

static REG_JS_ASYNC_FAIL: AttrHookRegistration = AttrHookRegistration {
    attr_name_utf8: c"消费队列".as_ptr(),
    attr_value_utf8: c"\"js.afail\"".as_ptr(),
    owner_name_utf8: c"订单程序集".as_ptr(),
    target_name_utf8: c"异步失败消费".as_ptr(),
    owner_attrs: OWNER_STREAM_ATTRS.as_ptr(),
    target_attrs: TARGET_GROUP_ASYNC_FAIL.as_ptr(),
    params: ONE_MSG_PARAM.as_ptr(),
    target_struct: ptr::null(),
    invoke_thunk: Some(js_async_fail_thunk),
    reserved_ptr: ptr::null(),
    abi_version: ATTR_HOOK_ABI_VERSION,
    struct_size: size_of::<AttrHookRegistration>() as u32,
    target_kind: attr_hook_target_kind::HANDLER,
    reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
    target_id: 0x0400_2005,
    owner_attr_count: 1,
    target_attr_count: 1,
    param_count: 1,
    return_type: SDT_NULL,
    reserved_u32: 0,
};

#[test]
fn declarative_mq_consumer_hooks_core_and_jetstream_auto_ack_nak() {
    init_mock_host();
    consumer::clear_routes_for_test();
    hook_log().lock().unwrap().clear();
    let released_before = RELEASED_TASK_COUNT.load(Ordering::SeqCst);

    let srv = MockNatsServer::start(None, None, None);
    let mut ret = MDataInf::zeroed();

    unsafe {
        // 1. Simulate easycl startup calling `_队列消费钩子注册` (slot 46)
        for (i, reg) in [
            &REG_CORE_GROUP,
            &REG_JS_SYNC_OK,
            &REG_JS_SYNC_FAIL,
            &REG_JS_ASYNC_OK,
            &REG_JS_ASYNC_FAIL,
        ]
        .iter()
        .enumerate()
        {
            let mut arg = make_ptr_arg((*reg) as *const AttrHookRegistration as usize);
            (commands::COMMANDS[commands::MQ_CONSUMER_HOOK_SLOT as usize].func)(
                &mut ret,
                1,
                &mut arg,
            );
            assert_eq!({ ret.value.int_val }, (i + 1) as i32);
        }

        // 2. Construct & connect client via EDK ABI
        let mut cli_obj_slot: *mut c_void = ptr::null_mut();
        let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
        self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

        (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
        let url_cs = CString::new(srv.url()).unwrap();
        let mut cargs = [self_arg, make_text_arg(&url_cs)];
        (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // 3. Create AUTO_JS stream covering js.*
        let sname = CString::new("AUTO_JS").unwrap();
        let subjs = CString::new(r#"["js.*"]"#).unwrap();
        let mut cr_args = [self_arg, make_text_arg(&sname), make_text_arg(&subjs)];
        (commands::COMMANDS[20].func)(&mut ret, 3, cr_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Limit max_deliver=1 on the two failing consumers so they don't loop infinitely on -NAK
        for cname in ["c_sync_fail", "c_async_fail"] {
            let filt = if cname == "c_sync_fail" {
                "js.fail"
            } else {
                "js.afail"
            };
            let c_cs = CString::new(cname).unwrap();
            let f_cs = CString::new(filt).unwrap();
            let mut cc_args = [
                self_arg,
                make_text_arg(&sname),
                make_text_arg(&c_cs),
                make_text_arg(&f_cs),
                make_i32_arg(1),
            ];
            (commands::COMMANDS[24].func)(&mut ret, 5, cc_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);
        }

        // 4. Start auto-consumers (slot 27) & verify count (slot 29)
        (commands::COMMANDS[27].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[29].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.int_val }, 5);

        // 5. Publish core event + 4 JetStream messages
        let c_subj = CString::new("events.login").unwrap();
        let c_body = CString::new("u=alice").unwrap();
        let mut p_core = [self_arg, make_text_arg(&c_subj), make_text_arg(&c_body)];
        (commands::COMMANDS[9].func)(&mut ret, 3, p_core.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        for (subj, body) in [
            ("js.ok", "payload-sync-ok"),
            ("js.fail", "payload-sync-fail"),
            ("js.aok", "payload-async-ok"),
            ("js.afail", "payload-async-fail"),
        ] {
            let s_cs = CString::new(subj).unwrap();
            let b_cs = CString::new(body).unwrap();
            let mut jp = [self_arg, make_text_arg(&s_cs), make_text_arg(&b_cs)];
            (commands::COMMANDS[22].func)(&mut ret, 3, jp.as_mut_ptr());
            let ack = take_ret_json(&ret);
            assert_eq!(ack["stream"], "AUTO_JS");
        }

        // 6. Wait for all 5 handlers & 4 auto ACK/NAK frames to settle
        let deadline = Instant::now() + Duration::from_secs(4);
        while Instant::now() < deadline {
            let log_len = hook_log().lock().unwrap().len();
            let ack_len = srv.ack_log().len();
            let rel = RELEASED_TASK_COUNT.load(Ordering::SeqCst);
            if log_len >= 5 && ack_len >= 4 && rel >= released_before + 2 {
                break;
            }
            std::thread::sleep(Duration::from_millis(15));
        }

        let hlog = hook_log().lock().unwrap().clone();
        assert!(hlog.contains(&("core_sync".into(), "events.login:u=alice".into(), 0)));
        assert!(hlog.contains(&("js_sync_ok".into(), "payload-sync-ok".into(), 1)));
        assert!(hlog.contains(&("js_sync_fail".into(), "payload-sync-fail".into(), 2)));
        assert!(hlog.contains(&("js_async_ok".into(), "payload-async-ok".into(), 3)));
        assert!(hlog.contains(&("js_async_fail".into(), "payload-async-fail".into(), 4)));

        let acks = srv.ack_log();
        assert!(
            acks.iter()
                .any(|r| r.consumer == "c_sync_ok" && r.seq == 1 && r.action == "+ACK"),
            "sync Ok handler must auto-send +ACK; got {acks:?}"
        );
        assert!(
            acks.iter()
                .any(|r| r.consumer == "c_sync_fail" && r.seq == 2 && r.action == "-NAK"),
            "sync @可错误 handler failure must auto-send -NAK; got {acks:?}"
        );
        assert!(
            acks.iter()
                .any(|r| r.consumer == "c_async_ok" && r.seq == 3 && r.action == "+ACK"),
            "async Ok handler must auto-send +ACK; got {acks:?}"
        );
        assert!(
            acks.iter()
                .any(|r| r.consumer == "c_async_fail" && r.seq == 4 && r.action == "-NAK"),
            "async @可错误 handler failure must auto-send -NAK; got {acks:?}"
        );
        assert!(
            RELEASED_TASK_COUNT.load(Ordering::SeqCst) >= released_before + 2,
            "async consumer tasks must be released via AsyncVTable::release_task"
        );

        // 7. Verify FREE_LIB_DATA shuts down all active background consumers cleanly
        assert_eq!(
            emq_on_notify(NotifyLib::FREE_LIB_DATA, 0, 0),
            notify_result::OK
        );
        (commands::COMMANDS[29].func)(&mut ret, 1, &mut self_arg);
        assert_eq!({ ret.value.int_val }, 0);

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
        assert!(cli_obj_slot.is_null());
    }

    consumer::clear_routes_for_test();
}
