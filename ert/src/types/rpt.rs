//! 数据类型 1「报表」 (rpt)

use edk::abi::*;

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(1);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("报表"),
    eg_name: edk::cstr!("rpt"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::HIDDEN.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 0,
    element_begin: core::ptr::null(),
};
