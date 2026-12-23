//! 数据类型 12「打印方向」 (PrintOrientation)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_enum_item!("混合", "OrientationMixed", -2, ""),
    edk::edk_enum_item!("水平", "OrientationHorizontal", 1, ""),
    edk::edk_enum_item!("垂直", "OrientationVertical", 2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("打印方向"),
    eg_name: edk::cstr!("PrintOrientation"),
    explain: edk::cstr!("打印方向"),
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
