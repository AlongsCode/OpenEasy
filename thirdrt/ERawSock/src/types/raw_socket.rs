//! 数据类型 0「原始套接字」 (RawSocket)

use edk::abi::*;

static CMDS_INDEX: [i32; 10] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("原始套接字"),
    eg_name: edk::cstr!("RawSocket"),
    explain: core::ptr::null(),
    cmd_count: 10,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 0,
    element_begin: core::ptr::null(),
};
