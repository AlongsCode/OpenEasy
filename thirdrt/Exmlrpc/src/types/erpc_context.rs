//! 数据类型 2「RPC上下文」 (ERPCContext)

use edk::abi::*;

static CMDS_INDEX: [i32; 11] = [
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50,
];

static ELEMENTS: [LibDataTypeElement; 1] = [
    edk::edk_struct_field!(
        "上下文句柄指针",
        "ContextPtr",
        SDT_INT_PTR,
        "内部 RPC 上下文智能指针（32/64位平台整数自动对齐）",
        ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
        0
    ),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("RPC上下文"),
    eg_name: edk::cstr!("ERPCContext"),
    explain: edk::cstr!("声明式 ERPC 方法、中间件与事件自动注入的请求上下文对象，用于获取客户句柄/IP/协议版本/原始载荷以及在中间件与方法间传递键值属性。"),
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
