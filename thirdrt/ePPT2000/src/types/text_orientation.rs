//! 数据类型 5「文本方向」 (TextOrientation)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 7] = [
    edk::edk_enum_item!("混合", "Mixed", -2, ""),
    edk::edk_enum_item!("水平", "Horizontal", 1, ""),
    edk::edk_enum_item!("向上", "Upward", 2, ""),
    edk::edk_enum_item!("向下", "Downward", 3, ""),
    edk::edk_enum_item!("远东垂直", "VerticalFarEast", 4, ""),
    edk::edk_enum_item!("垂直", "Vertical", 5, ""),
    edk::edk_enum_item!("远东水平旋转", "HorizontalRotatedFarEast", 6, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文本方向"),
    eg_name: edk::cstr!("TextOrientation"),
    explain: edk::cstr!("文本的方向"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 7,
    element_begin: ELEMENTS.as_ptr(),
};
