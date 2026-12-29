//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

pub mod attr_schema;
pub mod client;
pub mod commands;
pub mod constants;
pub mod protocol;
pub mod rpc_dispatch;
pub mod runtime;
pub mod server;
pub mod types;

fn exmlrpc_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "exmlrpc_ProcessNotifyLib",
    guid: "A36CFD538657479eBD7C0D287BBB3D95",
    name: "远程服务支持库",
    version: (2, 2, 0),
    rq_sys_ver: (6, 0),
    explain: "跨平台高性能远程服务支持库（v2.2）：同时兼容 ERPC 2.0（CRC32C/流控/取消）与原版 ERPC 1.0，支持无阻塞协程连接和发送（CommandState::ASYNC）以及声明式 @RPC服务 / @RPC方法 / @RPC中间件 / @RPC事件 与 @异步 / @可错误 深度集成。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大连大有吴涛易语言软件开发有限公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000远程服务\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: exmlrpc_on_notify,
}

#[cfg(test)]
mod abi_tests {
    use core::ffi::{c_char, c_void, CStr};
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    use edk::abi::*;

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    #[test]
    fn metadata_and_edk_abi_end_to_end() {
        // 1. 验证命令槽位与 SDT_INT_PTR 隐藏成员元数据
        assert_eq!(crate::commands::COMMANDS.len(), 53);
        assert_eq!(crate::types::TYPES.len(), 3);
        unsafe {
            let srv_type = &crate::types::TYPES[0];
            assert_eq!(srv_type.cmd_count, 20);
            assert_eq!(srv_type.element_count, 1);
            assert_eq!((*srv_type.element_begin).data_type, SDT_INT_PTR);

            let cli_type = &crate::types::TYPES[1];
            assert_eq!(cli_type.cmd_count, 21);
            assert_eq!(*cli_type.cmds_index.add(20), 52);
            assert_eq!(cli_type.element_count, 1);
            assert_eq!((*cli_type.element_begin).data_type, SDT_INT_PTR);

            let ctx_type = &crate::types::TYPES[2];
            assert_eq!(ctx_type.cmd_count, 11);
            assert_eq!(ctx_type.element_count, 1);
            assert_eq!((*ctx_type.element_begin).data_type, SDT_INT_PTR);

            let schema = &*crate::attr_schema::attr_schema_table();
            assert_eq!(schema.abi_version, ATTR_SCHEMA_ABI_VERSION);
            assert_eq!(schema.struct_size, core::mem::size_of::<AttrSchemaTable>() as u32);
            assert_eq!(schema.item_size, core::mem::size_of::<AttrSchemaItem>() as u32);
            assert_eq!(schema.reserved, 0);
            assert_eq!(schema.count, 4);
            let items = core::slice::from_raw_parts(schema.items, schema.count as usize);
            for item in items {
                assert!(!item.name_utf8.is_null());
                assert_eq!(item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
                assert_eq!(item.hook_flags, 0);
            }
        }

        // 2. 通过 EDK 原始 ABI 完整走一遍 CreateServer -> Start -> CreateClient -> Connect -> SendSynRequestText -> GetAllClient -> Release
        edk::host::set_notify_sys(Some(mock_notify_sys));

        let mut srv_obj_slot: *mut c_void = ptr::null_mut();
        let mut srv_self = MDataInf::zeroed();
        srv_self.dt_data_type = DT_IS_VAR | 0x0001_0001;
        let mut srv_slot_ptr: *mut c_void = (&mut srv_obj_slot as *mut *mut c_void) as *mut c_void;
        srv_self.value.pp_compound_data = &mut srv_slot_ptr as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        unsafe {
            (crate::commands::COMMANDS[0].func)(&mut ret, 1, &mut srv_self);
            assert!(!srv_obj_slot.is_null(), "ctor should populate SDT_INT_PTR slot");

            extern "system" fn abi_server_cb(msg_token: isize) {
                if let Some(d) = crate::runtime::lookup_server_delivery(msg_token as i32) {
                    if d.msg_kind == 2 {
                        let srv_ptr = ABI_TEST_SRV_PTR.load(std::sync::atomic::Ordering::Acquire);
                        let srv = unsafe { &*(srv_ptr as *const crate::server::ErpcServer) };
                        let mut out = b"abi:".to_vec();
                        out.extend_from_slice(&d.payload);
                        assert!(srv.send_to_request_code(&d.req_code, &out));
                    }
                }
            }
            static ABI_TEST_SRV_PTR: std::sync::atomic::AtomicUsize =
                std::sync::atomic::AtomicUsize::new(0);
            ABI_TEST_SRV_PTR.store(srv_obj_slot as usize, std::sync::atomic::Ordering::Release);

            // StartServer(port=0, cb, serial=false)
            let mut a_port = MDataInf::zeroed();
            a_port.dt_data_type = SDT_INT;
            a_port.value.int_val = 0;
            let mut a_cb = MDataInf::zeroed();
            a_cb.dt_data_type = SDT_SUB_PTR;
            a_cb.value.sub_code_adr = abi_server_cb as *const () as usize as _;
            let mut a_serial = MDataInf::zeroed();
            a_serial.dt_data_type = SDT_BOOL;
            a_serial.value.bool_val = 0;
            let mut start_args = [srv_self, a_port, a_cb, a_serial];
            (crate::commands::COMMANDS[1].func)(&mut ret, start_args.len() as i32, start_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            let port = (*(srv_obj_slot as *const crate::server::ErpcServer)).bound_port() as i32;
            assert!(port > 0);

            // CreateClient + ClientConnect
            let mut cli_obj_slot: *mut c_void = ptr::null_mut();
            let mut cli_self = MDataInf::zeroed();
            cli_self.dt_data_type = DT_IS_VAR | 0x0001_0002;
            let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
            cli_self.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;
            (crate::commands::COMMANDS[14].func)(&mut ret, 1, &mut cli_self);
            assert!(!cli_obj_slot.is_null());

            let host = b"127.0.0.1\0";
            let mut c_port = MDataInf::zeroed();
            c_port.dt_data_type = SDT_INT;
            c_port.value.int_val = port;
            let mut c_host = MDataInf::zeroed();
            c_host.dt_data_type = SDT_TEXT;
            c_host.value.text_ptr = host.as_ptr() as *mut c_char;
            let mut c_sync = MDataInf::zeroed();
            c_sync.dt_data_type = SDT_BOOL;
            c_sync.value.bool_val = 1;
            let mut conn_args = [cli_self, c_port, c_host, c_sync];
            (crate::commands::COMMANDS[15].func)(&mut ret, conn_args.len() as i32, conn_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // IsConnected (slot 30)
            (crate::commands::COMMANDS[30].func)(&mut ret, 1, &mut cli_self);
            assert_eq!({ ret.value.bool_val }, 1);

            // SendSynRequestText (slot 17)
            let req = b"hello-edk-abi\0";
            let mut s_req = MDataInf::zeroed();
            s_req.dt_data_type = SDT_TEXT;
            s_req.value.text_ptr = req.as_ptr() as *mut c_char;
            let mut out_text_ptr: *mut c_char = ptr::null_mut();
            let mut s_out = MDataInf::zeroed();
            s_out.dt_data_type = DT_IS_VAR | SDT_TEXT;
            s_out.value.pp_text = &mut out_text_ptr as *mut *mut c_char;
            let mut s_to = MDataInf::zeroed();
            s_to.dt_data_type = SDT_INT;
            s_to.value.int_val = 5000;
            let mut syn_args = [cli_self, s_req, s_out, s_to];
            (crate::commands::COMMANDS[17].func)(&mut ret, syn_args.len() as i32, syn_args.as_mut_ptr());
            assert_eq!({ ret.value.int_val }, 1);
            assert!(!out_text_ptr.is_null());
            assert_eq!(CStr::from_ptr(out_text_ptr).to_bytes(), b"abi:hello-edk-abi");
            edk::host::free(out_text_ptr as *mut c_void);

            // GetAllClient (slot 11) + GetClientProtocolVersion (slot 31)
            let mut ary_ptr: *mut c_void = ptr::null_mut();
            let mut g_ary = MDataInf::zeroed();
            g_ary.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_INT;
            g_ary.value.pp_ary_data = &mut ary_ptr as *mut *mut c_void;
            let mut all_args = [srv_self, g_ary];
            (crate::commands::COMMANDS[11].func)(&mut ret, all_args.len() as i32, all_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);
            assert!(!ary_ptr.is_null());
            let cnt = i32::from_ne_bytes(ptr::read_unaligned((ary_ptr as *const u8).add(4) as *const [u8; 4]));
            assert_eq!(cnt, 1);
            let handle = i32::from_ne_bytes(ptr::read_unaligned((ary_ptr as *const u8).add(8) as *const [u8; 4]));
            edk::host::free(ary_ptr);

            let mut p_h = MDataInf::zeroed();
            p_h.dt_data_type = SDT_INT;
            p_h.value.int_val = handle;
            let mut proto_args = [srv_self, p_h];
            (crate::commands::COMMANDS[31].func)(&mut ret, proto_args.len() as i32, proto_args.as_mut_ptr());
            assert_eq!({ ret.value.int_val }, 2, "client should auto-negotiate ERPC 2.0");

            // ReleaseClient (slot 23) + ServerRelease (slot 13)
            (crate::commands::COMMANDS[23].func)(&mut ret, 1, &mut cli_self);
            assert!(cli_obj_slot.is_null());
            (crate::commands::COMMANDS[13].func)(&mut ret, 1, &mut srv_self);
            assert!(srv_obj_slot.is_null());
        }
    }

    #[test]
    fn declarative_rpc_dispatch_and_middleware() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        crate::rpc_dispatch::clear_declarative_registries();

        // 验证 NAS_GET_ATTR_SCHEMA 回调返回 4 个属性（v2 ABI）
        let ret_ptr = crate::exmlrpc_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
        let tbl = unsafe { &*(ret_ptr as *const AttrSchemaTable) };
        assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(tbl.struct_size, core::mem::size_of::<AttrSchemaTable>() as u32);
        assert_eq!(tbl.item_size, core::mem::size_of::<AttrSchemaItem>() as u32);
        assert_eq!(tbl.reserved, 0);
        assert_eq!(tbl.count, 4);

        // 验证 tokio_handle() 单例幂等
        let h1 = crate::runtime::tokio_handle();
        let h2 = crate::runtime::tokio_handle();
        assert!(core::ptr::eq(h1, h2));

        // 验证前缀匹配规则
        assert!(crate::rpc_dispatch::rpc_middleware_matches("", "user.get"));
        assert!(crate::rpc_dispatch::rpc_middleware_matches("*", "user.get"));
        assert!(crate::rpc_dispatch::rpc_middleware_matches("user", "user.get"));
        assert!(!crate::rpc_dispatch::rpc_middleware_matches("user", "users.get"));
        assert!(crate::rpc_dispatch::rpc_middleware_matches("user.get", "user.get"));

        // 注册测试中间件（拒绝 token != ok）与测试方法 user.echo
        unsafe extern "C" fn mw_thunk(ctx_id: i64) -> i64 {
            if let Some(c) = crate::rpc_dispatch::get_rpc_ctx(ctx_id) {
                let tok = c.get_param_text("token");
                if tok != "ok" {
                    c.write_error_with_trace(401, "未授权", "RPC鉴权中间件", true);
                } else {
                    c.set_attr("uid", "99");
                }
            }
            0
        }
        unsafe extern "C" fn echo_thunk(ctx_id: i64) -> i64 {
            if let Some(c) = crate::rpc_dispatch::get_rpc_ctx(ctx_id) {
                let name = c.get_param_text("name");
                let uid = c.get_attr("uid", "0");
                c.write_ok_value(serde_json::json!({ "hello": name, "uid": uid }));
            }
            0
        }
        crate::rpc_dispatch::register_rpc_middleware("user", mw_thunk, false);
        crate::rpc_dispatch::register_rpc_method("user.echo", echo_thunk, false);

        let rt = crate::runtime::tokio_handle();
        // 1) 鉴权失败 -> 401
        let r1 = rt.block_on(crate::rpc_dispatch::try_dispatch_rpc_method(
            1,
            "127.0.0.1".into(),
            2,
            "1:00000001".into(),
            br#"{"method":"user.echo","params":{"name":"a","token":"bad"}}"#,
            false,
        ));
        let v1: serde_json::Value = serde_json::from_slice(&r1.unwrap()).unwrap();
        assert_eq!(v1["ok"], false);
        assert_eq!(v1["code"], 401);
        assert_eq!(v1["error"], "未授权");
        assert_eq!(v1["trace"], "RPC[user.echo] -> RPC鉴权中间件");

        // 2) 鉴权通过 -> 透传上下文 uid 并返回结果
        let r2 = rt.block_on(crate::rpc_dispatch::try_dispatch_rpc_method(
            1,
            "127.0.0.1".into(),
            2,
            "1:00000002".into(),
            r#"{"method":"user.echo","params":{"name":"易语言","token":"ok"}}"#.as_bytes(),
            false,
        ));
        let v2: serde_json::Value = serde_json::from_slice(&r2.unwrap()).unwrap();
        assert_eq!(v2["ok"], true);
        assert_eq!(v2["data"]["hello"], "易语言");
        assert_eq!(v2["data"]["uid"], "99");

        // 3) 未找到方法 -> 404
        let r3 = rt.block_on(crate::rpc_dispatch::try_dispatch_rpc_method(
            1,
            "127.0.0.1".into(),
            2,
            "1:00000003".into(),
            br#"{"method":"user.missing","params":{}}"#,
            false,
        ));
        let v3: serde_json::Value = serde_json::from_slice(&r3.unwrap()).unwrap();
        assert_eq!(v3["ok"], false);
        assert_eq!(v3["code"], 404);

        crate::rpc_dispatch::clear_declarative_registries();
    }
}
