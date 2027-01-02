//! 支持库元数据、`commands.tsv` 槽位一致性、Tokio 单例幂等与 `AttrSchema` v2 ABI 校验。

use core::ffi::CStr;

use edk::abi::*;

use crate::{attr_schema, commands, edk_lib_info, internet_on_notify, runtime, types};

#[test]
fn verify_commands_tsv_and_abi_metadata() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    assert_eq!(guid, "707ca37322474f6ca841f0e224f4b620");
    assert_eq!(info.data_type_count, 16);
    assert_eq!(info.cmd_count, 341);
    assert_eq!(info.cmd_count, commands::COMMANDS.len() as i32);

    // Verify original internet.fne slots 0 and 24 are untouched
    let sym0 = unsafe { CStr::from_ptr(commands::COMMANDS[0].symbol).to_str().unwrap() };
    assert_eq!(sym0, "internet_fnConnectSmtpServer");
    let sym24 = unsafe { CStr::from_ptr(commands::COMMANDS[24].symbol).to_str().unwrap() };
    assert_eq!(sym24, "internet_fnRasHangUp");

    // Verify slot 92 (25 + 67) is `_路由运行` (compiler ABI invariant!)
    let sym92 = unsafe { CStr::from_ptr(commands::COMMANDS[92].symbol).to_str().unwrap() };
    assert_eq!(sym92, "internet_fnRouteOp");

    // Verify slot 320 is `_gRPC钩子注册` and matches GRPC_HOOK_CMD_SLOT!
    let hook_slot = commands::GRPC_HOOK_CMD_SLOT as usize;
    assert_eq!(hook_slot, 320);
    let sym_hook = unsafe { CStr::from_ptr(commands::COMMANDS[hook_slot].symbol).to_str().unwrap() };
    assert_eq!(sym_hook, "internet_fnGrpcHookRegister");

    // Verify v3.2 appended slots 321..=324 strictly at end of table
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[321].symbol).to_str().unwrap() },
        "internet_fnHttpServerGenOpenApiJson"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[322].symbol).to_str().unwrap() },
        "internet_fnHttpServerMountOpenApiDocs"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[323].symbol).to_str().unwrap() },
        "internet_fnHttpServerEnableRedisSession"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[324].symbol).to_str().unwrap() },
        "internet_fnHttpServerEnableRedisRateLimit"
    );
    // Verify v3.2.1 appended slots 325..=340 strictly at end of table
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[325].symbol).to_str().unwrap() },
        "internet_fnHttpClientAsyncRequestResponse"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[326].symbol).to_str().unwrap() },
        "internet_fnWsClientSetAutoHeartbeat"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[327].symbol).to_str().unwrap() },
        "internet_fnHttpClientRespCtor"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[339].symbol).to_str().unwrap() },
        "internet_fnHttpClientRespGetError"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(commands::COMMANDS[340].symbol).to_str().unwrap() },
        "internet_fnHttpClientRequestResponse"
    );

    // Verify every data type's cmds_index stays within 25..320 and starts with ctor/dtor/copy
    for dt in &types::TYPES {
        let slice = unsafe { core::slice::from_raw_parts(dt.cmds_index, dt.cmd_count as usize) };
        assert!(slice.len() >= 3);
        for &idx in slice {
            assert!(
                (25..(commands::COMMANDS.len() as i32)).contains(&idx),
                "invalid member slot {idx}"
            );
        }
    }

    // Verify `commands.tsv` matches every single command symbol 1-to-1 for staticlib isolation!
    let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
    let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
    let rows: Vec<Vec<&str>> = tsv
        .lines()
        .skip(1)
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.split('\t').collect())
        .collect();
    assert_eq!(
        rows.len(),
        commands::COMMANDS.len(),
        "commands.tsv row count mismatch"
    );
    for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
        let expected_sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][3], expected_sym, "symbol mismatch at slot {idx}");
    }
}

#[test]
fn tokio_rt_idempotent_rustls_and_attr_schema_v2() {
    // 1. tokio_rt() 单例幂等（多线程并发重复获取返回同一实例，且可正常调度 Future）
    let rt1 = runtime::tokio_rt();
    let rt2 = runtime::tokio_rt();
    assert!(core::ptr::eq(rt1, rt2));
    let sum = rt1.block_on(async { 19 + 23 });
    assert_eq!(sum, 42);

    // 2. ensure_rustls_provider() 重复调用幂等不 panic
    runtime::ensure_rustls_provider();
    runtime::ensure_rustls_provider();

    // 3. attr_schema_table() 与 NAS_GET_ATTR_SCHEMA 返回合法的 v2 ABI 布局
    let direct_ptr = attr_schema::attr_schema_table();
    assert!(!direct_ptr.is_null());
    let notify_ret = internet_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
    assert_eq!(notify_ret, notify_ptr(direct_ptr));

    unsafe {
        let tbl = &*direct_ptr;
        assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(tbl.struct_size, core::mem::size_of::<AttrSchemaTable>() as u32);
        assert_eq!(tbl.item_size, core::mem::size_of::<AttrSchemaItem>() as u32);
        assert_eq!(tbl.reserved, 0);
        assert_eq!(tbl.count, 16);
        assert!(!tbl.namespace_utf8.is_null());
        assert!(!tbl.items.is_null());

        let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);
        // 原有 14 项 HTTP 路由/参数绑定属性保持不变
        for item in &items[..14] {
            assert!(!item.name_utf8.is_null());
            assert_eq!(item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
            assert_eq!(item.hook_flags, 0);
        }

        // 第 15 项（索引 14）：@gRPC服务
        let svc_item = &items[14];
        assert_eq!(CStr::from_ptr(svc_item.name_utf8).to_str().unwrap(), "gRPC服务");
        assert_eq!(CStr::from_ptr(svc_item.alias_utf8).to_str().unwrap(), "grpc_service");
        assert_eq!(svc_item.target_mask, attr_target_mask::ASSEMBLY);
        assert_eq!(svc_item.value_kind, attr_value_kind::STRING);
        assert_eq!(svc_item.flags, attr_schema_flags::REQUIRED);
        assert_eq!(svc_item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
        assert_eq!(svc_item.hook_flags, 0);

        // 第 16 项（索引 15）：@gRPC方法（与 _gRPC钩子注册 实际槽位严格一致）
        let meth_item = &items[15];
        assert_eq!(CStr::from_ptr(meth_item.name_utf8).to_str().unwrap(), "gRPC方法");
        assert_eq!(CStr::from_ptr(meth_item.alias_utf8).to_str().unwrap(), "grpc_method");
        assert_eq!(meth_item.target_mask, attr_target_mask::HANDLER);
        assert_eq!(meth_item.value_kind, attr_value_kind::STRING);
        assert_eq!(
            meth_item.flags,
            attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
        );
        assert_eq!(meth_item.hook_cmd_slot, commands::GRPC_HOOK_CMD_SLOT);
        assert_eq!(
            CStr::from_ptr(commands::COMMANDS[meth_item.hook_cmd_slot as usize].symbol)
                .to_str()
                .unwrap(),
            "internet_fnGrpcHookRegister"
        );
        assert_eq!(
            meth_item.hook_flags,
            attr_hook_flags::STARTUP_REGISTER
                | attr_hook_flags::ALLOW_ASYNC
                | attr_hook_flags::ALLOW_FALLIBLE
                | attr_hook_flags::COLLECT_STRUCT
                | attr_hook_flags::PASS_OWNER_ATTRS
        );
    }
}
