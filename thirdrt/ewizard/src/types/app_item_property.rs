//! 数据类型 1「程序项属性」 (AppItemProperty)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 12] = [
    edk::edk_enum_item!("名称", "Name", 1, "文本型数据", ElementState::NONE),
    edk::edk_enum_item!("备注", "Explain", 2, "需要文本型数据，如果设置时提供“$”特定字符串，则只清除已有备注内容中所有的标记和模板条件文本，而不实际置入“$”", ElementState::NONE),
    edk::edk_enum_item!("常量或资源值", "Context", 3, "数据类型根据具体常量或资源数据类型定", ElementState::NONE),
    edk::edk_enum_item!("数据类型", "DataType", 4, "譬如变量的数据类型、子程序和DLL命令的返回值数据类型等，数据类型为本支持库中所提供的“程序项数据类型”", ElementState::NONE),
    edk::edk_enum_item!("数组类型", "AryType", 5, "使用形如“xxx”或“xxx, xxx, ...”的格式文本分别提供单维和多维数组定义，其中“xxx”为数值，代表对应维的上限值", ElementState::NONE),
    edk::edk_enum_item!("静态", "Static", 6, "逻辑型数据", ElementState::NONE),
    edk::edk_enum_item!("参考", "ByRef", 7, "譬如变量的“参考”类型，DLL命令的“传址”类型等，为逻辑型数据", ElementState::NONE),
    edk::edk_enum_item!("可空", "AllowEmpty", 8, "逻辑型数据", ElementState::NONE),
    edk::edk_enum_item!("公开", "Public", 9, "逻辑型数据", ElementState::NONE),
    edk::edk_enum_item!("收缩", "Hidden", 10, "提供子程序的收缩隐藏状态，为逻辑型数据", ElementState::NONE),
    edk::edk_enum_item!("DLL库文件名", "DllLibFileName", 11, "文本型数据", ElementState::NONE),
    edk::edk_enum_item!("DLL库命令名", "DllLibCmdName", 12, "文本型数据", ElementState::NONE),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("程序项属性"),
    eg_name: edk::cstr!("AppItemProperty"),
    explain: edk::cstr!("本类型用作提供所有可用的程序项属性"),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::ENUM.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 12,
    element_begin: ELEMENTS.as_ptr(),
};
