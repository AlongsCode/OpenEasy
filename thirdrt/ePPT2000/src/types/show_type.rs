//! 数据类型 20「放映类型」 (ShowType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_enum_item!("演讲者放映", "ShowTypeSpeaker", 1, ""),
    edk::edk_enum_item!("自行浏览", "ShowTypeWindow", 2, ""),
    edk::edk_enum_item!("展览", "ShowTypeKiosk", 3, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("放映类型"),
    eg_name: edk::cstr!("ShowType"),
    explain: edk::cstr!("幻灯片的放映类型"),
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
