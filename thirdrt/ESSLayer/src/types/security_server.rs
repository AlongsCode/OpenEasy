//! 数据类型 0「保密服务器」 (SecurityServer)

use edk::abi::*;

static CMDS_INDEX: [i32; 14] = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!("服务器句柄", "S_SOCKET", SDT_INT, "服务器的句柄", ElementState::HIDDEN, 0),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("保密服务器"),
    eg_name: edk::cstr!("SecurityServer"),
    explain: core::ptr::null(),
    cmd_count: 14,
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
