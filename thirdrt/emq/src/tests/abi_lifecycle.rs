use core::ffi::c_void;
use core::ptr;
use std::ffi::CString;
use std::sync::Arc;

use edk::abi::*;

use crate::{client, commands, types};

use super::mock_host::{
    init_mock_host, make_bin_arg, make_i32_arg, make_i64_arg, make_text_arg, take_ret_json,
    take_ret_text, wait_task,
};
use super::mock_nats::MockNatsServer;

// ============================================================================
// Raw EDK ABI Async/Fallible Commands, JSON_DATA_TYPE & OBJECT_COPY Lifecycle
// ============================================================================

#[test]
fn edk_abi_async_fallible_and_object_copy_lifecycle() {
    init_mock_host();
    let srv = MockNatsServer::start(None, None, None);

    let mut slot_a: *mut c_void = ptr::null_mut();
    let mut ptr_a: *mut c_void = (&mut slot_a as *mut *mut c_void) as *mut c_void;
    let mut arg_a = MDataInf::zeroed();
    arg_a.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
    arg_a.value.pp_compound_data = &mut ptr_a as *mut *mut c_void;

    let mut slot_b: *mut c_void = ptr::null_mut();
    let mut ptr_b: *mut c_void = (&mut slot_b as *mut *mut c_void) as *mut c_void;
    let mut arg_b = MDataInf::zeroed();
    arg_b.dt_data_type = DT_IS_VAR | types::TYPE_MQ_CLIENT;
    arg_b.value.pp_compound_data = &mut ptr_b as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        // 1. Ctor (0) + 异步连接 (4)
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut arg_a);
        let url_cs = CString::new(srv.url()).unwrap();
        let mut ac_args = [arg_a, make_text_arg(&url_cs), make_i32_arg(3000)];
        (commands::COMMANDS[4].func)(&mut ret, 3, ac_args.as_mut_ptr());
        let snap = wait_task(ret.value.int64_val);
        assert_eq!(snap.bool_val, Some(true));
        assert_eq!(snap.err_code, 0);

        // 2. OBJECT_COPY (2): shallow copy slot_b = slot_a then invoke copy
        slot_b = slot_a;
        let mut copy_args = [arg_b, arg_a];
        (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
        assert_eq!(slot_a, slot_b);

        // Destroy A; B remains connected and usable!
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_a);
        assert!(slot_a.is_null());
        (commands::COMMANDS[7].func)(&mut ret, 1, &mut arg_b);
        assert_eq!({ ret.value.bool_val }, 1);

        // 3. Create stream & consumer, 异步持久发布 (23) -> JSON_DATA_TYPE, 异步拉取消息 (26) -> 队列消息
        let sname = CString::new("ASYNC_S").unwrap();
        let subjs = CString::new(r#"["as.*"]"#).unwrap();
        let mut cs_args = [arg_b, make_text_arg(&sname), make_text_arg(&subjs)];
        (commands::COMMANDS[20].func)(&mut ret, 3, cs_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        let cname = CString::new("c1").unwrap();
        let mut cc_args = [arg_b, make_text_arg(&sname), make_text_arg(&cname)];
        (commands::COMMANDS[24].func)(&mut ret, 3, cc_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        let psubj = CString::new("as.item").unwrap();
        let pbody = CString::new(r#"{"k":"你好","n":7}"#).unwrap();
        let pid = CString::new("mid-77").unwrap();
        let mut ajp_args = [
            arg_b,
            make_text_arg(&psubj),
            make_text_arg(&pbody),
            make_text_arg(&pid),
        ];
        (commands::COMMANDS[23].func)(&mut ret, 4, ajp_args.as_mut_ptr());
        let jsnap = wait_task(ret.value.int64_val);
        assert_eq!(jsnap.err_code, 0);
        let ack = jsnap.json_val.expect("expected JSON_DATA_TYPE PubAck");
        assert_eq!(ack["stream"], "ASYNC_S");
        assert_eq!(ack["seq"], 1);
        assert_eq!(ack["duplicate"], false);

        // 异步拉取消息 (26) -> returns TYPE_QUEUE_MSG compound box!
        let mut apull_args = [
            arg_b,
            make_text_arg(&sname),
            make_text_arg(&cname),
            make_i32_arg(2000),
        ];
        (commands::COMMANDS[26].func)(&mut ret, 4, apull_args.as_mut_ptr());
        let msnap = wait_task(ret.value.int64_val);
        assert_eq!(msnap.err_code, 0);
        let (mdt, mbox_addr) = msnap.compound_ptr.expect("expected 队列消息 compound");
        assert_eq!(mdt, types::TYPE_QUEUE_MSG);
        assert_ne!(mbox_addr, 0);

        let mut msg_self = MDataInf::zeroed();
        msg_self.dt_data_type = types::TYPE_QUEUE_MSG;
        msg_self.value.compound_data = mbox_addr as *mut c_void;

        // Call 队列消息.是否有效(45), 取主题(38), 取序号(44), 取文本(40), 取JSON(42), 取消息头JSON(43), 确认(33)
        (commands::COMMANDS[45].func)(&mut ret, 1, &mut msg_self);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[38].func)(&mut ret, 1, &mut msg_self);
        assert_eq!(take_ret_text(&ret), "as.item");
        (commands::COMMANDS[44].func)(&mut ret, 1, &mut msg_self);
        assert_eq!({ ret.value.int64_val }, 1);
        (commands::COMMANDS[40].func)(&mut ret, 1, &mut msg_self);
        assert_eq!(take_ret_text(&ret), r#"{"k":"你好","n":7}"#);
        (commands::COMMANDS[42].func)(&mut ret, 1, &mut msg_self);
        let body_json = take_ret_json(&ret);
        assert_eq!(body_json["k"], "你好");
        assert_eq!(body_json["n"], 7);
        (commands::COMMANDS[43].func)(&mut ret, 1, &mut msg_self);
        let hdr_json = take_ret_json(&ret);
        assert_eq!(hdr_json["Nats-Msg-Id"], "mid-77");
        // Test 拒绝(30ms) via EDK ABI then re-pull and 确认(33)
        let mut nak_args = [msg_self, make_i64_arg(30)];
        (commands::COMMANDS[34].func)(&mut ret, 2, nak_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[31].func)(&mut ret, 1, &mut msg_self);
        edk::host::free(mbox_addr as *mut c_void);

        (commands::COMMANDS[26].func)(&mut ret, 4, apull_args.as_mut_ptr());
        let msnap2 = wait_task(ret.value.int64_val);
        assert_eq!(msnap2.err_code, 0);
        let (_, mbox_addr2) = msnap2
            .compound_ptr
            .expect("expected redelivered 队列消息");
        let mut msg_self2 = MDataInf::zeroed();
        msg_self2.dt_data_type = types::TYPE_QUEUE_MSG;
        msg_self2.value.compound_data = mbox_addr2 as *mut c_void;
        (commands::COMMANDS[33].func)(&mut ret, 1, &mut msg_self2);
        assert_eq!({ ret.value.bool_val }, 1);
        (commands::COMMANDS[31].func)(&mut ret, 1, &mut msg_self2);
        edk::host::free(mbox_addr2 as *mut c_void);

        // 异步发布 (10) & 异步发布字节集 (12) + 异步请求 (14) success & 503 error paths
        let bsubj = CString::new("bin.async").unwrap();
        let (barg, braw) = make_bin_arg(&[1, 2, 3, 4]);
        let mut ab_args = [arg_b, make_text_arg(&bsubj), barg];
        (commands::COMMANDS[12].func)(&mut ret, 3, ab_args.as_mut_ptr());
        let bsnap = wait_task(ret.value.int64_val);
        assert_eq!(bsnap.bool_val, Some(true));
        assert_eq!(bsnap.err_code, 0);
        edk::host::free(braw as *mut c_void);

        // Responder on another client to verify 异步请求 (14) success path
        let resp_cli = Arc::new(client::MqClientInner::new());
        assert!(resp_cli.connect_sync(&srv.url(), Some(2000)));
        let rsid = resp_cli.subscribe_sync("rpc.async.hi", None);
        let resp_bg = Arc::clone(&resp_cli);
        let rthr = std::thread::spawn(move || {
            let req = resp_bg.next_sub_msg_sync(rsid, Some(2000));
            assert!(req.is_valid());
            assert!(req.reply_sync(&format!("ok:{}", req.text())));
        });
        let okreq_subj = CString::new("rpc.async.hi").unwrap();
        let okreq_body = CString::new("ping").unwrap();
        let mut ar_ok = [
            arg_b,
            make_text_arg(&okreq_subj),
            make_text_arg(&okreq_body),
            make_i32_arg(2000),
        ];
        (commands::COMMANDS[14].func)(&mut ret, 4, ar_ok.as_mut_ptr());
        let ok_snap = wait_task(ret.value.int64_val);
        assert_eq!(ok_snap.err_code, 0);
        assert_eq!(ok_snap.text_val.as_deref(), Some("ok:ping"));
        rthr.join().unwrap();
        resp_cli.close();

        let noreq_subj = CString::new("no.one.here").unwrap();
        let noreq_body = CString::new("hi").unwrap();
        let mut ar_args = [
            arg_b,
            make_text_arg(&noreq_subj),
            make_text_arg(&noreq_body),
            make_i32_arg(1000),
        ];
        (commands::COMMANDS[14].func)(&mut ret, 4, ar_args.as_mut_ptr());
        let rsnap = wait_task(ret.value.int64_val);
        assert_ne!(rsnap.err_code, 0);
        assert!(rsnap.err_msg.unwrap_or_default().contains("503"));

        // Destroy B
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_b);
        assert!(slot_b.is_null());
    }
}
