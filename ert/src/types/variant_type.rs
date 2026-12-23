//! 数据类型 49「变体类型」 (VariantType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 15] = [
    edk::edk_enum_item!("未知", "Unknown", -1, ""),
    edk::edk_enum_item!("空", "Empty", 0, ""),
    edk::edk_enum_item!("数值型", "Number", 1, ""),
    edk::edk_enum_item!("文本型", "Text", 2, ""),
    edk::edk_enum_item!("逻辑型", "Bool", 3, ""),
    edk::edk_enum_item!("日期型", "Date", 4, ""),
    edk::edk_enum_item!("对象型", "Object", 5, ""),
    edk::edk_enum_item!("错误值型", "Error", 6, ""),
    edk::edk_enum_item!("数值型数组", "NumberArray", 7, ""),
    edk::edk_enum_item!("文本型数组", "TextArray", 8, ""),
    edk::edk_enum_item!("逻辑型数组", "BoolArray", 9, ""),
    edk::edk_enum_item!("日期型数组", "DateArray", 10, ""),
    edk::edk_enum_item!("对象型数组", "ObjectArray", 11, ""),
    edk::edk_enum_item!("错误值型数组", "ErrorArray", 12, ""),
    edk::edk_enum_item!("变体型数组", "VariantArray", 13, ""),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(49);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("变体类型"),
    eg_name: edk::cstr!("VariantType"),
    explain: edk::cstr!("提供变体型中所能够容纳数据类型的枚举值"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 15,
    element_begin: ELEMENTS.as_ptr(),
};
