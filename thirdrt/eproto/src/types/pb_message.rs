//! 数据类型 0「PB消息」（`PbMessage`），1 个隐藏 `SDT_INT_PTR` 成员持有 `Box<PbMessage>`。

use edk::abi::*;

static CMDS_INDEX: [i32; 43] = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42,
];

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "消息指针",
    "MessagePtr",
    SDT_INT_PTR,
    "内部 PBMessage 动态消息容器指针（32/64位平台整数自动对齐）",
    ElementState(ElementState::HAS_DEFAULT_VALUE.raw() | ElementState::HIDDEN.raw()),
    0
)];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("PB消息"),
    eg_name: edk::cstr!("PbMessage"),
    explain: edk::cstr!("跨平台动态 Protobuf（proto2/proto3）消息对象，支持按字段号读写标量、定长、ZigZag、文本、字节集、子消息与重复字段，并可直接编解码标准二进制线格式。"),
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
