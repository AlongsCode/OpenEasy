//! 数据类型 21「指针类型」 (PointerType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 5] = [
    edk::edk_enum_item!("无指针", "SlideShowPointerNone", 0, ""),
    edk::edk_enum_item!("箭头", "SlideShowPointerArrow", 1, ""),
    edk::edk_enum_item!("画笔", "SlideShowPointerPen", 2, ""),
    edk::edk_enum_item!("隐藏", "SlideShowPointerAlwaysHidden", 3, ""),
    edk::edk_enum_item!("自动箭头", "PointerAutoArrow", 4, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("指针类型"),
    eg_name: edk::cstr!("PointerType"),
    explain: edk::cstr!("幻灯片放映时的指针类型"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 5,
    element_begin: ELEMENTS.as_ptr(),
};
