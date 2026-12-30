//! 数据类型 0「远程服务」 (ERPCServer)

use edk::abi::*;

static CMDS_INDEX: [i32; 21] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 27, 28, 31, 32, 33, 34, 53,
];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!(
        "服务器的数据结构指针",
        "ServerDataPtr",
        SDT_INT_PTR,
        "内部远程服务实例指针（32/64位平台整数自动对齐）",
        ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
        0
    ),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("远程服务"),
    eg_name: edk::cstr!("ERPCServer"),
    explain: edk::cstr!("基于 Tokio 的跨平台高性能远程服务（自动同时兼容 ERPC 2.0 与原版 ERPC 1.0 客户端）"),
    cmd_count: CMDS_INDEX.len() as i32,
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
