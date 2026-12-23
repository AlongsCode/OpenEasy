//! 数据类型 2「程序项数据类型」 (AppItemDataType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 11] = [
    edk::edk_enum_item!("空白型", "null", 0, "", ElementState::NONE),
    edk::edk_enum_item!("字节型", "byte", 1, "", ElementState::NONE),
    edk::edk_enum_item!("短整数型", "short", 2, "", ElementState::NONE),
    edk::edk_enum_item!("整数型", "int", 3, "", ElementState::NONE),
    edk::edk_enum_item!("长整数型", "int64", 4, "", ElementState::NONE),
    edk::edk_enum_item!("小数型", "float", 5, "", ElementState::NONE),
    edk::edk_enum_item!("双精度小数型", "double", 6, "", ElementState::NONE),
    edk::edk_enum_item!("逻辑型", "bool", 7, "", ElementState::NONE),
    edk::edk_enum_item!("日期时间型", "DateTime", 8, "", ElementState::NONE),
    edk::edk_enum_item!("文本型", "text", 9, "", ElementState::NONE),
    edk::edk_enum_item!("字节集型", "bin", 10, "", ElementState::NONE),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("程序项数据类型"),
    eg_name: edk::cstr!("AppItemDataType"),
    explain: edk::cstr!("本类型用作提供程序项的数据类型值"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 11,
    element_begin: ELEMENTS.as_ptr(),
};
