//! 数据类型 18「文字组效果」 (TextUnitEffect)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 4] = [
    edk::edk_enum_item!("混合", "AnimateUnitMixed", -2, ""),
    edk::edk_enum_item!("逐段", "AnimateByParagraph", 0, ""),
    edk::edk_enum_item!("逐字", "AnimateByWord", 1, ""),
    edk::edk_enum_item!("逐字符", "AnimateByCharacter", 2, ""),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("文字组效果"),
    eg_name: edk::cstr!("TextUnitEffect"),
    explain: edk::cstr!("文字组效果"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 4,
    element_begin: ELEMENTS.as_ptr(),
};
