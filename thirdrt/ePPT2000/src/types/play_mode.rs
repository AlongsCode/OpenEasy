//! 数据类型 19「放映方式」 (PlayMode)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_enum_item!("人工", "SlideShowManualAdvance", 1, ""),
    edk::edk_enum_item!("幻灯片时间", "SlideShowUseSlideTimings", 2, ""),
    edk::edk_enum_item!("排练时间", "SlideShowRehearseNewTimings", 3, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("放映方式"),
    eg_name: edk::cstr!("PlayMode"),
    explain: edk::cstr!("幻灯片的放映方式"),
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
