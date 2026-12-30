//! 数据类型 1「请求客户端」 (ERPCClient)

use edk::abi::*;

static CMDS_INDEX: [i32; 22] = [
    14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 29, 30, 35, 36, 37, 38, 39, 52, 54,
];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!(
        "客户端数据结构指针",
        "ClientDataPtr",
        SDT_INT_PTR,
        "内部远程客户端实例指针（32/64位平台整数自动对齐）",
        ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
        0
    ),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("请求客户端"),
    eg_name: edk::cstr!("ERPCClient"),
    explain: edk::cstr!("基于 Tokio 的跨平台高性能远程客户端（默认使用 ERPC 2.0 协议，可选切换兼容 1.0 服务端）"),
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
