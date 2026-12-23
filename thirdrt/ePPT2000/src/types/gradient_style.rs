//! 数据类型 8「过渡样式」 (GradientStyle)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 8] = [
    edk::edk_enum_item!("混合", "GradientMixed", -2, ""),
    edk::edk_enum_item!("水平", "GradientHorizontal", 1, ""),
    edk::edk_enum_item!("垂直", "GradientVertical", 2, ""),
    edk::edk_enum_item!("斜上", "GradientDiagonalUp", 3, ""),
    edk::edk_enum_item!("斜下", "GradientDiagonalDown", 4, ""),
    edk::edk_enum_item!("角部辐射", "GradientFromCorner", 5, ""),
    edk::edk_enum_item!("从标题", "GradientFromTitle", 6, ""),
    edk::edk_enum_item!("从中央", "GradientFromCenter", 7, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("过渡样式"),
    eg_name: edk::cstr!("GradientStyle"),
    explain: edk::cstr!("颜色的过度样式"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 8,
    element_begin: ELEMENTS.as_ptr(),
};
