//! 数据类型 1「表更改信息类型」 (table_alter)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 4] = [
    edk::edk_struct_field!("字段名", "field_name", SDT_TEXT, "当修改类型为#修改字段时使用本成员作为旧字段名。当为#删除字段时本成员为准备删除的字段名"),
    edk::edk_struct_field!("字段信息", "field_info", SDT_TEXT, "当修改类型为#增加索引时本成员作为索引使用的字段。如果需要使用多个字段可以通过“,“分割。如”fieldname1,fieldname2,fieldname3“"),
    edk::edk_struct_field!("索引名", "index", SDT_TEXT, "当修改类型为#增加索引或#删除索引时本成员作为索引名使用"),
    edk::edk_struct_field!("主键名", "primary", SDT_TEXT, "当修改类型为#增加主键时本成员作为主键名使用"),
];

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("表更改信息类型"),
    eg_name: edk::cstr!("table_alter"),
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
    element_count: 4,
    element_begin: ELEMENTS.as_ptr(),
};
