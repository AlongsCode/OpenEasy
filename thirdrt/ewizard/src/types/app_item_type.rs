//! 数据类型 0「程序项类型」 (AppItemType)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 13] = [
    edk::edk_enum_item!("程序集", "Module", 1, "", ElementState::NONE),
    edk::edk_enum_item!("子程序", "Sub", 2, "子程序可以“子程序名称”或“程序集名.子程序名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("全局变量", "GlobalVar", 4, "", ElementState::NONE),
    edk::edk_enum_item!("程序集变量", "ModuleVar", 8, "程序集变量以“程序集名.变量名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("局部变量", "LocalVar", 16, "局部变量以“子程序名.局部变量名”或“程序集名.子程序名.局部变量名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("子程序参数", "SubArg", 32, "子程序参数以“子程序名.参数名”或“程序集名.子程序名.参数名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("数据类型", "DataType", 64, "", ElementState::NONE),
    edk::edk_enum_item!("数据类型成员", "DataTypeElement", 128, "数据类型成员以“数据类型名.成员名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("DLL命令", "DllCmd", 256, "", ElementState::NONE),
    edk::edk_enum_item!("DLL命令参数", "DllCmdArg", 512, "DLL命令参数以“DLL命令名.参数名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("窗口", "Win", 1024, "", ElementState::NONE),
    edk::edk_enum_item!("窗口组件", "WinControl", 2048, "窗口组件以“窗口名.窗口组件名”格式来表示", ElementState::NONE),
    edk::edk_enum_item!("常量或资源", "Resource", 4096, "", ElementState::NONE),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("程序项类型"),
    eg_name: edk::cstr!("AppItemType"),
    explain: edk::cstr!("本类型用作提供所有可用的程序项类型"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 13,
    element_begin: ELEMENTS.as_ptr(),
};
