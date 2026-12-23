//! 数据类型 0「下载对象」 (Download)

use edk::abi::*;

static CMDS_INDEX: [i32; 18] = [19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 39, 66, 69];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!("文件句柄", "DownFileHandle", SDT_INT, "下载文件句柄", ElementState::HIDDEN, 0),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("下载对象"),
    eg_name: edk::cstr!("Download"),
    explain: core::ptr::null(),
    cmd_count: 18,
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
