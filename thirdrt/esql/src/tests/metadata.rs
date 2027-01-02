use core::ffi::CStr;
use core::mem::size_of;

use edk::abi::*;

use crate::{attr_schema, commands, edk_lib_info, esql_on_notify, types};

// ----------------------------------------------------------------------------
// Metadata, AttrSchema v2 & commands.tsv Parity
// ----------------------------------------------------------------------------

#[test]
fn verify_metadata_attr_schema_and_commands_tsv() {
    let info = unsafe { &*edk_lib_info() };
    let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
    let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
    assert_eq!(guid, "c9a3f7624e1b4d85a7291f0b63e8c403");
    assert_eq!(name, "统一数据库支持库");
    assert_eq!(
        (info.major_version, info.minor_version, info.build_number),
        (1, 1, 0)
    );
    assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
    assert_eq!(
        (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
        (1, 0)
    );
    assert_eq!(info.data_type_count, 3);
    assert_eq!(info.cmd_count, 56);
    assert_eq!(info.cmd_count, commands::COMMANDS.len() as i32);

    // Verify AttrSchema v2 table via NAS_GET_ATTR_SCHEMA
    let ret_ptr = esql_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
    assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
    let schema = unsafe { &*(ret_ptr as *const AttrSchemaTable) };
    assert_eq!(schema.abi_version, ATTR_SCHEMA_ABI_VERSION);
    assert_eq!(schema.struct_size, size_of::<AttrSchemaTable>() as u32);
    assert_eq!(schema.item_size, size_of::<AttrSchemaItem>() as u32);
    assert_eq!(schema.count, 7);

    let items = unsafe { core::slice::from_raw_parts(schema.items, schema.count as usize) };
    assert_eq!(items[0].hook_cmd_slot, attr_schema::ENTITY_REGISTER_SLOT);
    assert_eq!(items[0].hook_cmd_slot, 34);
    assert_eq!(
        items[0].hook_flags,
        attr_hook_flags::STARTUP_REGISTER | attr_hook_flags::COLLECT_STRUCT
    );
    assert_eq!(items[0].target_mask, attr_target_mask::DATA_TYPE);
    for item in &items[1..] {
        assert_eq!(item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
        assert_eq!(item.target_mask, attr_target_mask::MEMBER);
    }

    // Verify slot 34 symbol matches `_数据库实体注册`
    let reg_cmd = &commands::COMMANDS[attr_schema::ENTITY_REGISTER_SLOT as usize];
    let reg_sym = unsafe { CStr::from_ptr(reg_cmd.symbol).to_str().unwrap() };
    let reg_name = unsafe { CStr::from_ptr(reg_cmd.info.name).to_str().unwrap() };
    assert_eq!(reg_sym, "esql_fnEntityRegister");
    assert_eq!(reg_name, "_数据库实体注册");
    assert!(reg_cmd.info.state.contains(CommandState::HIDDEN));

    // Verify data types have SDT_INT_PTR hidden field and ctor/dtor/copy
    for dt in &types::TYPES {
        assert_eq!(dt.element_count, 1);
        let elem = unsafe { &*dt.element_begin };
        assert_eq!(elem.data_type, SDT_INT_PTR);
        let slots = unsafe { core::slice::from_raw_parts(dt.cmds_index, dt.cmd_count as usize) };
        assert!(slots.len() >= 3);
        assert!(commands::COMMANDS[slots[0] as usize]
            .info
            .state
            .contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[slots[1] as usize]
            .info
            .state
            .contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[slots[2] as usize]
            .info
            .state
            .contains(CommandState::OBJECT_COPY));
    }

    // Verify commands.tsv matches COMMANDS 1-to-1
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
        assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
        assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
        assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
    }
}
