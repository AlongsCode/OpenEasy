//! 数据类型 7「文本垂直定位」 (TextVerticalAnchor)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 6] = [
    edk::edk_enum_item!("混合", "VerticalAnchorMixed", -2, ""),
    edk::edk_enum_item!("顶部", "AnchorTop", 1, ""),
    edk::edk_enum_item!("顶部基线", "AnchorTopBaseline", 2, ""),
    edk::edk_enum_item!("中部", "AnchorMiddle", 3, ""),
    edk::edk_enum_item!("底部", "AnchorBottom", 4, ""),
    edk::edk_enum_item!("底部基线", "AnchorBottomBaseline", 1, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文本垂直定位"),
    eg_name: edk::cstr!("TextVerticalAnchor"),
    explain: edk::cstr!("文本的垂直定位方式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 6,
    element_begin: ELEMENTS.as_ptr(),
};
