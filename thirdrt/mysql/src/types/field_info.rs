//! 数据类型 0「字段信息类型」 (field_info)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 10] = [
    edk::edk_struct_field!("类型", "type", SDT_INT, "本结构的类型 #字段基本类型 或 #字段附加类型。为#字段基本类型时主键与索引将被忽略；为#字段附加类型时，除主键与索引外其它元素将被忽略。", ElementState::HAS_DEFAULT_VALUE, 1),
    edk::edk_struct_field!("字段名", "field_name", SDT_TEXT, "如果为中文字段名请在字段名两边加“`”，如：`姓名`。"),
    edk::edk_struct_field!("字段类型", "field_type", SDT_INT, "详细类型说明，请参见本支持库定义的字段类型常量"),
    edk::edk_struct_field!("列内容为空", "not_null", SDT_BOOL, "如果为真则允许列内容为空，如果为假则列内容不能为空"),
    edk::edk_struct_field!("列数据默认值", "field_default", SDT_TEXT, "列内容的默认值，如果没有默认值为空字符串"),
    edk::edk_struct_field!("自增量标记", "increment", SDT_BOOL, "如果为真则当前字段具有自增量属性，即在插入新数据时该字段会在原有最大值的基础上自动增加1，设置次属性。详细介绍请参考MYSQL手册"),
    edk::edk_struct_field!("附加类型信息", "type_append", SDT_INT, "附加与字段的属性，其值为 #最大长度 #无符号 #以0填充 #二进制。可以把属性相加，如 #无符号 + #以0填充。属性具体含义请参见MYSQL手册"),
    edk::edk_struct_field!("附加内容", "content_append", SDT_TEXT, "如果附加类型信息具有 #最大长度 类型那么这个参数为最大长度，如果字段类型为 #枚举 或 #集合 那么这个参数为枚举或集合的取值范围，如果本结构类型为 #字段附加类型，并且为索引。那么本成员变量为索引名"),
    edk::edk_struct_field!("主键", "primary_key", SDT_TEXT, "设置为主键的字段名，如“fieldname”。为#附加类型时有效，每个表中只可以有一个主键，具体作用请参见MYSQL手册"),
    edk::edk_struct_field!("索引", "index", SDT_TEXT, "设置为索引的字段名可以有多个，通过“,”分割，如“fieldname1,fieldname2,fieldname3”。为#附加类型时有效，具体作用请参见MYSQL手册"),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("字段信息类型"),
    eg_name: edk::cstr!("field_info"),
    explain: core::ptr::null(),
    cmd_count: 0,
    cmds_index: core::ptr::null(),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 10,
    element_begin: ELEMENTS.as_ptr(),
};
