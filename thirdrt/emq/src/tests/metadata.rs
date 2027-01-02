use core::ffi::CStr;
use core::mem::size_of;

use edk::abi::*;

use crate::{commands, edk_lib_info, emq_on_notify, types, EXPORTED_COMMANDS, EXPORTED_TYPES};

// ============================================================================
// Metadata, commands.tsv 1-to-1 Parity, AttrSchema v2 & Tokio Singleton
// ============================================================================

#[test]
fn verify_metadata_commands_tsv_and_attr_schema_v2() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
    assert_eq!(guid, "95c6b8147d0e4a62b3e94f7a2c8d1e06");
    assert_eq!(name, "消息队列支持库");
    assert_eq!(
        (info.major_version, info.minor_version, info.build_number),
        (1, 0, 0)
    );
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!(
        (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
        (1, 0)
    );
    assert_eq!(info.data_type_count, 2);
    assert_eq!(info.cmd_count, 47);
    assert_eq!(commands::COMMANDS.len(), 47);

    // Verify Android OS flags promoted via with_android_commands / with_android_types
    assert_ne!(info.state.raw() & LibState::OS_ANDROID.raw(), 0);
    assert_ne!(
        EXPORTED_TYPES[0].state.raw() & DataTypeState::OS_ANDROID.raw(),
        0
    );
    assert_ne!(
        EXPORTED_TYPES[1].state.raw() & DataTypeState::OS_ANDROID.raw(),
        0
    );
    assert_ne!(
        EXPORTED_COMMANDS[3].info.state.raw() & CommandState::OS_ANDROID.raw(),
        0
    );

    // Verify Type 0 (消息队列客户端) & Type 1 (队列消息)
    assert_eq!(types::TYPES[0].cmd_count, 30);
    assert_eq!(types::TYPES[1].cmd_count, 16);
    assert!(commands::COMMANDS[0]
        .info
        .state
        .contains(CommandState::OBJECT_CONSTRUCT));
    assert!(commands::COMMANDS[1]
        .info
        .state
        .contains(CommandState::OBJECT_FREE));
    assert!(commands::COMMANDS[2]
        .info
        .state
        .contains(CommandState::OBJECT_COPY));
    assert!(commands::COMMANDS[30]
        .info
        .state
        .contains(CommandState::OBJECT_CONSTRUCT));
    assert!(commands::COMMANDS[31]
        .info
        .state
        .contains(CommandState::OBJECT_FREE));
    assert!(commands::COMMANDS[32]
        .info
        .state
        .contains(CommandState::OBJECT_COPY));

    // Verify hook command slot matches COMMANDS[MQ_CONSUMER_HOOK_SLOT]
    let hook_slot = commands::MQ_CONSUMER_HOOK_SLOT as usize;
    assert_eq!(hook_slot, 46);
    let hook_cmd = &commands::COMMANDS[hook_slot];
    assert_eq!(
        unsafe { CStr::from_ptr(hook_cmd.info.name).to_str().unwrap() },
        "_队列消费钩子注册"
    );
    assert_eq!(
        unsafe { CStr::from_ptr(hook_cmd.symbol).to_str().unwrap() },
        "emq_fnConsumerHookRegister"
    );
    assert!(hook_cmd.info.state.contains(CommandState::HIDDEN));

    // Verify AttrSchema v2 via NAS_GET_ATTR_SCHEMA
    let ret_ptr = emq_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
    assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
    unsafe {
        let tbl = &*(ret_ptr as *const AttrSchemaTable);
        assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(tbl.struct_size, size_of::<AttrSchemaTable>() as u32);
        assert_eq!(tbl.item_size, size_of::<AttrSchemaItem>() as u32);
        assert_eq!(tbl.count, 3);
        let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);

        // Item 0: @消费队列
        assert_eq!(
            CStr::from_ptr(items[0].name_utf8).to_str().unwrap(),
            "消费队列"
        );
        assert_eq!(
            CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(),
            "mq_consumer"
        );
        assert_eq!(
            CStr::from_ptr(items[0].group_utf8).to_str().unwrap(),
            "消息队列"
        );
        assert_eq!(items[0].target_mask, attr_target_mask::HANDLER);
        assert_eq!(
            items[0].flags,
            attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
        );
        assert_eq!(items[0].hook_cmd_slot, commands::MQ_CONSUMER_HOOK_SLOT);
        assert_eq!(
            items[0].hook_flags,
            attr_hook_flags::STARTUP_REGISTER
                | attr_hook_flags::ALLOW_ASYNC
                | attr_hook_flags::ALLOW_FALLIBLE
                | attr_hook_flags::PASS_OWNER_ATTRS
        );

        // Item 1: @消费组
        assert_eq!(
            CStr::from_ptr(items[1].name_utf8).to_str().unwrap(),
            "消费组"
        );
        assert_eq!(
            CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(),
            "mq_group"
        );
        assert_eq!(
            items[1].target_mask,
            attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY
        );
        assert_eq!(items[1].hook_cmd_slot, NO_HOOK_CMD_SLOT);

        // Item 2: @消费流
        assert_eq!(
            CStr::from_ptr(items[2].name_utf8).to_str().unwrap(),
            "消费流"
        );
        assert_eq!(
            CStr::from_ptr(items[2].alias_utf8).to_str().unwrap(),
            "mq_stream"
        );
        assert_eq!(
            items[2].target_mask,
            attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY
        );
        assert_eq!(items[2].hook_cmd_slot, NO_HOOK_CMD_SLOT);
    }

    // Verify commands.tsv 1-to-1 symbol parity
    let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
    let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
    let rows: Vec<Vec<&str>> = tsv
        .lines()
        .skip(1)
        .filter(|l| !l.trim().is_empty())
        .map(|l| l.split('\t').collect())
        .collect();
    assert_eq!(rows.len(), commands::COMMANDS.len());
    for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
        let sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
        let cname = unsafe { CStr::from_ptr(cmd.info.name).to_str().unwrap() };
        assert!(
            sym.starts_with("emq_fn"),
            "symbol {sym} must start with emq_fn"
        );
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
        assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
    }

    // Verify Tokio singleton & Rustls provider idempotency
    let rt1 = types::tokio_rt();
    let rt2 = types::tokio_rt();
    assert!(core::ptr::eq(rt1, rt2));
    types::ensure_rustls_provider();
    types::ensure_rustls_provider();
}
