//! 数据类型 6「文本水平定位」 (TextHorizontalAnchor)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_enum_item!("居中", "AnchorCenter", 2, ""),
    edk::edk_enum_item!("无", "AnchorNone", 1, ""),
    edk::edk_enum_item!("混合", "AnchorMixed", -2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文本水平定位"),
    eg_name: edk::cstr!("TextHorizontalAnchor"),
    explain: edk::cstr!("文本的水平定位方式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 3,
    element_begin: ELEMENTS.as_ptr(),
};
