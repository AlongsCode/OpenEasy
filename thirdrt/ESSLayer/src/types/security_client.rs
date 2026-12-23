//! 数据类型 1「保密客户端」 (SecurityClient)

use edk::abi::*;

static CMDS_INDEX: [i32; 13] = [14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!("连接句柄", "C_SOCKET", SDT_INT, "连接句柄", ElementState::HIDDEN, 0),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("保密客户端"),
    eg_name: edk::cstr!("SecurityClient"),
    explain: core::ptr::null(),
    cmd_count: 13,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};
