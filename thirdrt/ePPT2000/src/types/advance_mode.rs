//! 数据类型 14「动画高级模式」 (AdvanceMode)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_enum_item!("混合", "AdvanceModeMixed", -2, ""),
    edk::edk_enum_item!("单击", "AdvanceOnClick", 1, ""),
    edk::edk_enum_item!("时间间隔", "AdvanceOnTime", 2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("动画高级模式"),
    eg_name: edk::cstr!("AdvanceMode"),
    explain: edk::cstr!("动画高级模式。"),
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
