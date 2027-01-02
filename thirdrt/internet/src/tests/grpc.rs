//! 原生 HTTP/2 gRPC 帧编解码、h2c 自动挂载集成测试（字节集/结构体/异步/可错误）与 TLS ALPN h2 测试。

use core::ffi::{c_char, c_void, CStr};
use std::sync::Arc;

use edk::abi::*;

use crate::{commands, grpc, http_server, runtime};

use super::harness::{
    mock_complete_text, mock_create_task, mock_notify_sys, wait_mock_task_bin_or_err,
};

#[test]
fn grpc_frame_codec_and_percent_encoding() {
    // 1. 未压缩帧编解码（空载荷 + 二进制载荷）
    let empty_f = grpc::encode_grpc_frame(&[], false).unwrap();
    assert_eq!(empty_f, vec![0, 0, 0, 0, 0]);
    assert_eq!(grpc::decode_grpc_frame(&empty_f).unwrap(), Vec::<u8>::new());

    let payload = b"\x08\x2A\x12\x06hello!";
    let raw_f = grpc::encode_grpc_frame(payload, false).unwrap();
    assert_eq!(raw_f[0], 0);
    assert_eq!(
        u32::from_be_bytes([raw_f[1], raw_f[2], raw_f[3], raw_f[4]]) as usize,
        payload.len()
    );
    assert_eq!(grpc::decode_grpc_frame(&raw_f).unwrap(), payload);

    // 2. gzip 压缩帧编解码
    let big = "OpenEasy-gRPC-HTTP2-Native-".repeat(64);
    let gz_f = grpc::encode_grpc_frame(big.as_bytes(), true).unwrap();
    assert_eq!(gz_f[0], 1);
    assert!(
        gz_f.len() < big.len(),
        "gzip frame should be smaller than raw payload"
    );
    assert_eq!(grpc::decode_grpc_frame(&gz_f).unwrap(), big.as_bytes());

    // 3. 畸形帧拦截
    assert_eq!(
        grpc::decode_grpc_frame(&[]).unwrap_err().0,
        grpc::GRPC_INVALID_ARGUMENT
    );
    assert_eq!(
        grpc::decode_grpc_frame(&[0, 0, 0, 1]).unwrap_err().0,
        grpc::GRPC_INVALID_ARGUMENT
    );
    assert_eq!(
        grpc::decode_grpc_frame(&[2, 0, 0, 0, 0]).unwrap_err().0,
        grpc::GRPC_INTERNAL
    );
    assert_eq!(
        grpc::decode_grpc_frame(&[0, 0, 0, 0, 10, 1, 2])
            .unwrap_err()
            .0,
        grpc::GRPC_INVALID_ARGUMENT
    );
    assert_eq!(
        grpc::decode_grpc_frame(&[0, 0, 0, 0, 1, 0xAA, 0xBB])
            .unwrap_err()
            .0,
        grpc::GRPC_INVALID_ARGUMENT
    );
    assert_eq!(
        grpc::decode_grpc_frame(&[1, 0, 0, 0, 3, 0xFF, 0xFF, 0xFF])
            .unwrap_err()
            .0,
        grpc::GRPC_INTERNAL
    );
    assert_eq!(
        grpc::decode_grpc_frame_with_encoding(&gz_f, "snappy")
            .unwrap_err()
            .0,
        grpc::GRPC_UNIMPLEMENTED
    );

    // 4. grpc-message percent-encoding 往返（保留字面 `+` 与 UTF-8 中文）
    let msg = "找不到用户 #42 (a+b=100%)";
    let enc = grpc::grpc_percent_encode(msg);
    assert!(enc.is_ascii());
    assert!(enc.contains("%25"));
    assert!(enc.contains('+'));
    assert_eq!(grpc::grpc_percent_decode(&enc), msg);
}

#[test]
fn grpc_h2c_end_to_end_hooks_bytes_struct_async_and_errors() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
    grpc::clear_global_grpc_handlers_for_test();

    // ---- 1. 定义带真实 ReflectStructDesc v2 (@字段号) 的请求/响应结构体 ----
    #[repr(C)]
    struct CalcReq {
        a: i32,
        _pad0: u32,
        b: i64,
        label: *mut c_char,
        tags: *mut u8,
        raw: *mut u8,
    }

    #[repr(C)]
    struct CalcResp {
        sum: i64,
        summary: *mut c_char,
        doubled_tags: *mut u8,
        echo_raw: *mut u8,
    }

    static ATTR_TAG_1: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"1".as_ptr(),
    }];
    static ATTR_TAG_2: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"2".as_ptr(),
    }];
    static ATTR_TAG_5: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"5".as_ptr(),
    }];
    static ATTR_TAG_7: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"7".as_ptr(),
    }];
    static ATTR_TAG_8: [ReflectAttrKv; 1] = [ReflectAttrKv {
        name_utf8: c"字段号".as_ptr(),
        value_utf8: c"8".as_ptr(),
    }];

    let req_fields = [
        ReflectFieldDesc {
            name_utf8: c"a".as_ptr(),
            json_name_utf8: c"a".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcReq, a) as u32,
            elem_size: 4,
            flags: 0,
            type_kind: reflect_type::INT,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_1.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"b".as_ptr(),
            json_name_utf8: c"b".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcReq, b) as u32,
            elem_size: 8,
            flags: 0,
            type_kind: reflect_type::INT64,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_2.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"label".as_ptr(),
            json_name_utf8: c"label".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcReq, label) as u32,
            elem_size: core::mem::size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_5.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"tags".as_ptr(),
            json_name_utf8: c"tags".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcReq, tags) as u32,
            elem_size: 4,
            flags: reflect_field_flag::IS_ARRAY,
            type_kind: reflect_type::INT,
            array_dims: 1,
            reserved: 0,
            attrs: ATTR_TAG_7.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"raw".as_ptr(),
            json_name_utf8: c"raw".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcReq, raw) as u32,
            elem_size: core::mem::size_of::<*mut u8>() as u32,
            flags: 0,
            type_kind: reflect_type::BIN,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_8.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
    ];

    let req_desc = ReflectStructDesc {
        name_utf8: c"CalcReq".as_ptr(),
        fields: req_fields.as_ptr(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: core::mem::size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0010,
        byte_size: core::mem::size_of::<CalcReq>() as u32,
        field_count: req_fields.len() as u32,
        flags: 0,
        attrs: core::ptr::null(),
        attr_count: 0,
        field_size: core::mem::size_of::<ReflectFieldDesc>() as u32,
    };

    let resp_fields = [
        ReflectFieldDesc {
            name_utf8: c"sum".as_ptr(),
            json_name_utf8: c"sum".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcResp, sum) as u32,
            elem_size: 8,
            flags: 0,
            type_kind: reflect_type::INT64,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_1.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"summary".as_ptr(),
            json_name_utf8: c"summary".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcResp, summary) as u32,
            elem_size: core::mem::size_of::<*mut c_char>() as u32,
            flags: 0,
            type_kind: reflect_type::TEXT,
            array_dims: 0,
            reserved: 0,
            attrs: ATTR_TAG_2.as_ptr(),
            attr_count: 1,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"doubled_tags".as_ptr(),
            json_name_utf8: c"doubled_tags".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcResp, doubled_tags) as u32,
            elem_size: 4,
            flags: reflect_field_flag::IS_ARRAY,
            type_kind: reflect_type::INT,
            array_dims: 1,
            reserved: 0,
            attrs: core::ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
        ReflectFieldDesc {
            name_utf8: c"echo_raw".as_ptr(),
            json_name_utf8: c"echo_raw".as_ptr(),
            sub_desc: core::ptr::null(),
            offset: core::mem::offset_of!(CalcResp, echo_raw) as u32,
            elem_size: core::mem::size_of::<*mut u8>() as u32,
            flags: 0,
            type_kind: reflect_type::BIN,
            array_dims: 0,
            reserved: 0,
            attrs: core::ptr::null(),
            attr_count: 0,
            reserved2: 0,
        },
    ];

    let resp_desc = ReflectStructDesc {
        name_utf8: c"CalcResp".as_ptr(),
        fields: resp_fields.as_ptr(),
        new_fn: None,
        release_fn: None,
        abi_version: REFLECT_ABI_VERSION,
        struct_size: core::mem::size_of::<ReflectStructDesc>() as u32,
        type_id: 0x4100_0011,
        byte_size: core::mem::size_of::<CalcResp>() as u32,
        field_count: resp_fields.len() as u32,
        flags: 0,
        attrs: core::ptr::null(),
        attr_count: 0,
        field_size: core::mem::size_of::<ReflectFieldDesc>() as u32,
    };

    // ---- 2. 定义 4 个模拟编译器生成的 PfnAttrHookInvoke Thunk ----

    // (a) 字节集 Echo + 第 2 参数读取请求元数据 JSON
    unsafe extern "C" fn echo_bin_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 2 || args.is_null() {
            return -1;
        }
        let a0 = *args;
        let a1 = *args.add(1);
        let req = edk::marshal::bin_to_slice(a0.value.bin_ptr);
        let meta = if a1.value.text_ptr.is_null() {
            String::new()
        } else {
            CStr::from_ptr(a1.value.text_ptr)
                .to_string_lossy()
                .into_owned()
        };
        let meta_val: serde_json::Value =
            serde_json::from_str(&meta).unwrap_or(serde_json::Value::Null);
        let trace = meta_val["x-req-id"].as_str().unwrap_or("");
        let cli_hdr = meta_val["x-client"].as_str().unwrap_or("");
        let mut out = Vec::new();
        out.extend_from_slice(b"echo:");
        out.extend_from_slice(req);
        out.extend_from_slice(format!("|{cli_hdr}|{trace}").as_bytes());
        if !out_ret.is_null() {
            (*out_ret).dt_data_type = SDT_BIN;
            (*out_ret).value.bin_ptr = edk::host::clone_bin(&out);
        }
        0
    }

    // (b) 结构体请求 -> 结构体响应 Thunk
    unsafe extern "C" fn calc_struct_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = *args;
        let req = &*(a0.value.compound_data as *const CalcReq);
        let label = if req.label.is_null() {
            String::new()
        } else {
            CStr::from_ptr(req.label).to_string_lossy().into_owned()
        };
        let sum = (req.a as i64) + req.b;
        let mut doubled = Vec::<i32>::new();
        if !req.tags.is_null() {
            let cnt = core::ptr::read_unaligned(req.tags.add(4) as *const i32).max(0) as usize;
            let base = req.tags.add(8) as *const i32;
            for i in 0..cnt {
                doubled.push(core::ptr::read_unaligned(base.add(i)) * 2);
            }
        }
        let raw_in = edk::marshal::bin_to_slice(req.raw);

        // 分配响应结构体
        let resp_mem = edk::host::alloc(core::mem::size_of::<CalcResp>()) as *mut CalcResp;
        core::ptr::write_bytes(resp_mem as *mut u8, 0, core::mem::size_of::<CalcResp>());
        (*resp_mem).sum = sum;
        (*resp_mem).summary = edk::host::clone_text(&format!("计算:{label}({sum})"));
        let arr_bytes = 8 + doubled.len() * 4;
        let arr = edk::host::alloc(arr_bytes) as *mut u8;
        core::ptr::write_unaligned(arr as *mut i32, 1);
        core::ptr::write_unaligned(arr.add(4) as *mut i32, doubled.len() as i32);
        for (i, &v) in doubled.iter().enumerate() {
            core::ptr::write_unaligned(arr.add(8 + i * 4) as *mut i32, v);
        }
        (*resp_mem).doubled_tags = arr;
        (*resp_mem).echo_raw = edk::host::clone_bin(raw_in);

        if !out_ret.is_null() {
            (*out_ret).dt_data_type = 0x4100_0011;
            (*out_ret).value.compound_data = resp_mem as *mut c_void;
        }
        0
    }

    // (c) @可错误 同步处理器（返回标准 gRPC NOT_FOUND = 5 及 UTF-8 错误信息）
    unsafe extern "C" fn fallible_err_thunk(
        argc: i32,
        _args: *const MDataInf,
        _out_ret: *mut MDataInf,
        out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 {
            return -1;
        }
        if !out_err.is_null() {
            let err = &mut *(out_err as *mut ErrorInfoData);
            err.code = grpc::GRPC_NOT_FOUND;
            err.msg = edk::host::clone_text("找不到计算任务: #404+retry");
            err.source = edk::host::clone_text("demo.Calc/FailCheck");
            err.trace = core::ptr::null_mut();
        }
        1
    }

    // (d) @异步 文本处理器（模拟协程在 Tokio 后台完成并返回 SDT_TEXT）
    unsafe extern "C" fn async_greet_thunk(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 1 || args.is_null() {
            return -1;
        }
        let a0 = *args;
        let name = if a0.value.text_ptr.is_null() {
            String::new()
        } else {
            CStr::from_ptr(a0.value.text_ptr)
                .to_string_lossy()
                .into_owned()
        };
        let tid = mock_create_task();
        runtime::tokio_rt().spawn(async move {
            tokio::time::sleep(std::time::Duration::from_millis(10)).await;
            let reply = format!("你好异步gRPC:{name}");
            mock_complete_text(tid, reply.as_ptr(), reply.len());
        });
        if !out_ret.is_null() {
            (*out_ret).dt_data_type = SDT_INT64;
            (*out_ret).value.int64_val = tid;
        }
        0
    }

    // ---- 3. 通过真实 ABI 槽位 320 (`_gRPC钩子注册`) 注册以上 4 个处理器 ----
    let owner_attrs = [ReflectAttrKv {
        name_utf8: c"gRPC服务".as_ptr(),
        value_utf8: c"\"demo.Calc\"".as_ptr(),
    }];
    let echo_params = [
        AttrHookParamDesc {
            name_utf8: c"payload".as_ptr(),
            struct_desc: core::ptr::null(),
            attrs: core::ptr::null(),
            type_id: SDT_BIN,
            attr_count: 0,
        },
        AttrHookParamDesc {
            name_utf8: c"meta".as_ptr(),
            struct_desc: core::ptr::null(),
            attrs: core::ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        },
    ];
    let struct_params = [AttrHookParamDesc {
        name_utf8: c"req".as_ptr(),
        struct_desc: &req_desc,
        attrs: core::ptr::null(),
        type_id: 0x4100_0010,
        attr_count: 0,
    }];
    let bin_params = [AttrHookParamDesc {
        name_utf8: c"req".as_ptr(),
        struct_desc: core::ptr::null(),
        attrs: core::ptr::null(),
        type_id: SDT_BIN,
        attr_count: 0,
    }];
    let text_params = [AttrHookParamDesc {
        name_utf8: c"name".as_ptr(),
        struct_desc: core::ptr::null(),
        attrs: core::ptr::null(),
        type_id: SDT_TEXT,
        attr_count: 0,
    }];

    let regs = [
        AttrHookRegistration {
            attr_name_utf8: c"gRPC方法".as_ptr(),
            attr_value_utf8: c"\"Echo\"".as_ptr(),
            owner_name_utf8: c"计算服务".as_ptr(),
            target_name_utf8: c"回显".as_ptr(),
            owner_attrs: owner_attrs.as_ptr(),
            target_attrs: core::ptr::null(),
            params: echo_params.as_ptr(),
            target_struct: core::ptr::null(),
            invoke_thunk: Some(echo_bin_thunk),
            reserved_ptr: core::ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::HANDLER,
            reg_flags: attr_hook_reg_flags::HAS_RETURN,
            target_id: 0x0400_0101,
            owner_attr_count: owner_attrs.len() as u32,
            target_attr_count: 0,
            param_count: echo_params.len() as u32,
            return_type: SDT_BIN,
            reserved_u32: 0,
        },
        AttrHookRegistration {
            attr_name_utf8: c"gRPC方法".as_ptr(),
            attr_value_utf8: c"\"Add\"".as_ptr(),
            owner_name_utf8: c"计算服务".as_ptr(),
            target_name_utf8: c"加法".as_ptr(),
            owner_attrs: owner_attrs.as_ptr(),
            target_attrs: core::ptr::null(),
            params: struct_params.as_ptr(),
            target_struct: &resp_desc,
            invoke_thunk: Some(calc_struct_thunk),
            reserved_ptr: core::ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::HANDLER,
            reg_flags: attr_hook_reg_flags::HAS_RETURN,
            target_id: 0x0400_0102,
            owner_attr_count: owner_attrs.len() as u32,
            target_attr_count: 0,
            param_count: struct_params.len() as u32,
            return_type: 0x4100_0011,
            reserved_u32: 0,
        },
        AttrHookRegistration {
            attr_name_utf8: c"gRPC方法".as_ptr(),
            attr_value_utf8: c"\"FailCheck\"".as_ptr(),
            owner_name_utf8: c"计算服务".as_ptr(),
            target_name_utf8: c"失败检查".as_ptr(),
            owner_attrs: owner_attrs.as_ptr(),
            target_attrs: core::ptr::null(),
            params: bin_params.as_ptr(),
            target_struct: core::ptr::null(),
            invoke_thunk: Some(fallible_err_thunk),
            reserved_ptr: core::ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::HANDLER,
            reg_flags: attr_hook_reg_flags::IS_FALLIBLE | attr_hook_reg_flags::HAS_RETURN,
            target_id: 0x0400_0103,
            owner_attr_count: owner_attrs.len() as u32,
            target_attr_count: 0,
            param_count: bin_params.len() as u32,
            return_type: SDT_BIN,
            reserved_u32: 0,
        },
        AttrHookRegistration {
            attr_name_utf8: c"gRPC方法".as_ptr(),
            attr_value_utf8: c"\"/demo.Async/Greet\"".as_ptr(),
            owner_name_utf8: c"异步服务".as_ptr(),
            target_name_utf8: c"异步问候".as_ptr(),
            owner_attrs: core::ptr::null(),
            target_attrs: core::ptr::null(),
            params: text_params.as_ptr(),
            target_struct: core::ptr::null(),
            invoke_thunk: Some(async_greet_thunk),
            reserved_ptr: core::ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::HANDLER,
            reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::HAS_RETURN,
            target_id: 0x0400_0104,
            owner_attr_count: 0,
            target_attr_count: 0,
            param_count: text_params.len() as u32,
            return_type: SDT_TEXT,
            reserved_u32: 0,
        },
    ];

    for (idx, reg) in regs.iter().enumerate() {
        let mut arg0 = MDataInf::zeroed();
        arg0.dt_data_type = SDT_PTR;
        arg0.value.uintptr_val = (reg as *const AttrHookRegistration) as usize;
        let mut ret = MDataInf::zeroed();
        unsafe {
            (commands::COMMANDS[commands::GRPC_HOOK_CMD_SLOT as usize].func)(
                &mut ret,
                1,
                &mut arg0,
            );
        }
        assert_eq!(unsafe { ret.value.int_val }, (idx + 1) as i32);
    }

    // ---- 4. 启动原生 HTTP/2 (h2c) gRPC服务器并验证元数据 ----
    let srv = Arc::new(grpc::GrpcServerInner::new());
    assert!(srv.start("127.0.0.1:0", "", ""));
    assert!(srv.is_running());
    let port = srv.port();
    assert!(port > 0);
    assert_eq!(srv.method_count(), 4);
    let methods_json = srv.methods_json();
    assert!(methods_json.contains("/demo.Calc/Echo"));
    assert!(methods_json.contains("/demo.Calc/Add"));
    assert!(methods_json.contains("/demo.Calc/FailCheck"));
    assert!(methods_json.contains("/demo.Async/Greet"));

    // ---- 5. 连接 gRPC客户端并执行完整集成测试 ----
    let cli = Arc::new(grpc::GrpcClientInner::new());
    cli.set_header("x-client", "openeasy-v31");
    assert!(cli.connect_sync(&format!("http://127.0.0.1:{port}"), Some(5000)));

    // A. 同步字节集调用 + 默认请求头 + 单次调用元数据 JSON
    let echo_resp = cli
        .call_bytes_sync("/demo.Calc/Echo", b"ping-123", "{\"x-req-id\":\"req-99\"}")
        .expect("Echo RPC should succeed");
    assert_eq!(echo_resp, b"echo:ping-123|openeasy-v31|req-99");
    assert_eq!(cli.last_status(), grpc::GRPC_OK);
    assert_eq!(cli.last_error(), "");
    assert!(cli.response_metadata_json().contains("\"grpc-status\":\"0\""));

    // B. 完整结构体调用（调用结构 -> Protobuf Wire -> HTTP/2 -> 服务端解码 -> Thunk -> 编码 -> 客户端解码）
    unsafe {
        let label_ptr = edk::host::clone_text("测试订单");
        let tags_arr = edk::host::alloc(8 + 3 * 4) as *mut u8;
        core::ptr::write_unaligned(tags_arr as *mut i32, 1);
        core::ptr::write_unaligned(tags_arr.add(4) as *mut i32, 3);
        core::ptr::write_unaligned(tags_arr.add(8) as *mut i32, 10);
        core::ptr::write_unaligned(tags_arr.add(12) as *mut i32, 20);
        core::ptr::write_unaligned(tags_arr.add(16) as *mut i32, 30);
        let raw_bin = edk::host::clone_bin(&[0xDE, 0xAD, 0xBE, 0xEF]);

        let mut req_val = CalcReq {
            a: 15,
            _pad0: 0,
            b: 27,
            label: label_ptr,
            tags: tags_arr,
            raw: raw_bin,
        };
        let req_sarg = ReflectStructArg {
            desc: &req_desc,
            data: (&mut req_val as *mut CalcReq) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: core::mem::size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0010,
            flags: reflect_struct_arg_flag::NONE,
        };
        let mut req_md = MDataInf::zeroed();
        req_md.dt_data_type = SDT_PTR;
        req_md.value.uintptr_val = (&req_sarg as *const ReflectStructArg) as usize;

        let mut resp_slot: *mut c_void = core::ptr::null_mut();
        let resp_sarg = ReflectStructArg {
            desc: &resp_desc,
            data: (&mut resp_slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: core::mem::size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_0011,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let mut resp_md = MDataInf::zeroed();
        resp_md.dt_data_type = SDT_PTR;
        resp_md.value.uintptr_val = (&resp_sarg as *const ReflectStructArg) as usize;

        assert!(
            cli.call_struct_sync("/demo.Calc/Add", &req_md, &resp_md, ""),
            "CallStruct failed: {}",
            cli.last_error()
        );
        assert_eq!(cli.last_status(), grpc::GRPC_OK);
        assert!(!resp_slot.is_null());

        let resp_ref = &*(resp_slot as *const CalcResp);
        assert_eq!(resp_ref.sum, 42);
        assert_eq!(
            CStr::from_ptr(resp_ref.summary).to_str().unwrap(),
            "计算:测试订单(42)"
        );
        let out_cnt = core::ptr::read_unaligned(resp_ref.doubled_tags.add(4) as *const i32);
        assert_eq!(out_cnt, 3);
        let out_tags = resp_ref.doubled_tags.add(8) as *const i32;
        assert_eq!(core::ptr::read_unaligned(out_tags.add(0)), 20);
        assert_eq!(core::ptr::read_unaligned(out_tags.add(1)), 40);
        assert_eq!(core::ptr::read_unaligned(out_tags.add(2)), 60);
        assert_eq!(
            edk::marshal::bin_to_slice(resp_ref.echo_raw),
            &[0xDE, 0xAD, 0xBE, 0xEF]
        );

        // 清理测试结构体资源
        edk::host::free(label_ptr as *mut c_void);
        edk::host::free(tags_arr as *mut c_void);
        edk::host::free(raw_bin as *mut c_void);
        grpc::release_pb_struct_ptr(
            edk::reflect::StructDescRef::from_ptr(&resp_desc).unwrap(),
            resp_slot,
        );
    }

    // C. 服务端 @异步 处理器 + 客户端异步调用（异步调用字节集）
    let async_tid = cli.call_bytes_async(
        "/demo.Async/Greet".to_string(),
        b"OpenEasy".to_vec(),
        String::new(),
    );
    let async_out = wait_mock_task_bin_or_err(async_tid).expect("async gRPC should succeed");
    assert_eq!(async_out, "你好异步gRPC:OpenEasy".as_bytes());
    assert_eq!(cli.last_status(), grpc::GRPC_OK);

    // D. 未注册路径 -> grpc-status = 12 (UNIMPLEMENTED)
    let unimpl = cli.call_bytes_sync("/demo.Calc/NoSuchMethod", b"", "");
    assert!(unimpl.is_err());
    assert_eq!(cli.last_status(), grpc::GRPC_UNIMPLEMENTED);
    assert!(cli.last_message().contains("/demo.Calc/NoSuchMethod"));

    // E. @可错误 处理器 -> 错误码与 UTF-8 错误信息经 Trailers 精确回传（同步 & 异步）
    let fail_sync = cli.call_bytes_sync("/demo.Calc/FailCheck", b"x", "");
    assert!(fail_sync.is_err());
    assert_eq!(cli.last_status(), grpc::GRPC_NOT_FOUND);
    assert_eq!(cli.last_message(), "找不到计算任务: #404+retry");

    let fail_tid = cli.call_bytes_async(
        "/demo.Calc/FailCheck".to_string(),
        b"x".to_vec(),
        String::new(),
    );
    let fail_async = wait_mock_task_bin_or_err(fail_tid);
    assert_eq!(
        fail_async,
        Err((grpc::GRPC_NOT_FOUND, "找不到计算任务: #404+retry".to_string()))
    );

    cli.close();
    srv.stop();
    assert!(!srv.is_running());
}

#[test]
fn grpc_tls_h2_alpn_and_explicit_handler_precedence() {
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let tmp_dir = std::env::temp_dir().join(format!(
        "internet_grpc_tls_test_{}",
        uuid::Uuid::new_v4().simple()
    ));
    let _ = std::fs::create_dir_all(&tmp_dir);
    let cert_path = tmp_dir.join("grpc_cert.pem");
    let key_path = tmp_dir.join("grpc_key.pem");
    http_server::generate_self_signed_cert(
        "localhost,127.0.0.1",
        cert_path.to_str().unwrap(),
        key_path.to_str().unwrap(),
    )
    .expect("generate self-signed cert for gRPC TLS");

    let srv = Arc::new(grpc::GrpcServerInner::new());
    srv.register_handler(
        "/tls.Demo/SecurePing",
        grpc::GrpcHandler::Custom(Arc::new(|payload, meta| {
            let tok = meta.get("authorization").cloned().unwrap_or_default();
            let mut out = format!("tls-ok:{tok}:").into_bytes();
            out.extend_from_slice(payload);
            Ok(out)
        })),
    );
    assert!(
        srv.start(
            ":0",
            cert_path.to_str().unwrap(),
            key_path.to_str().unwrap()
        ),
        "gRPC TLS start failed: {}",
        srv.last_error()
    );
    let port = srv.port();
    assert!(port > 0);

    let cli = Arc::new(grpc::GrpcClientInner::new());
    cli.set_insecure_tls(true);
    cli.set_header("authorization", "Bearer sec-42");
    assert!(
        cli.connect_sync(&format!("https://127.0.0.1:{port}"), Some(5000)),
        "gRPC TLS connect failed: {}",
        cli.last_error()
    );

    let got = cli
        .call_bytes_sync("/tls.Demo/SecurePing", b"secret-msg", "")
        .expect("gRPC TLS call failed");
    assert_eq!(got, b"tls-ok:Bearer sec-42:secret-msg");
    assert_eq!(cli.last_status(), grpc::GRPC_OK);

    cli.close();
    srv.stop();
    let _ = std::fs::remove_dir_all(&tmp_dir);
}
