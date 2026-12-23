//! 数据类型 33「字段信息」 (FieldInf)

use edk::abi::*;

static ELEMENTS: [LibDataTypeElement; 3] = [
    edk::edk_struct_field!("名称", "name", SDT_TEXT, "名称文本的长度必须在 16 个字符以内"),
    edk::edk_struct_field!("类型", "type", SDT_INT, "可以为以下常量值之一： 1、#字节型； 2、#短整数型； 3、#整数型； 4、#长整数型； 5、#小数型； 6、#双精度小数型； 7、#逻辑型； 8、#日期时间型； 10、#文本型； 11、#字节集型； 12、#备注型"),
    edk::edk_struct_field!("最大文本长度", "MaxTextLen", SDT_INT, "本成员仅当字段类型为“文本型”时才有效，用作指定文本的最大可能长度，其值范围必须在 1 到 512 之间。如果字段类型不为“文本型”，本成员将被忽略", ElementState::HAS_DEFAULT_VALUE, 20),
];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(33);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("字段信息"),
    eg_name: edk::cstr!("FieldInf"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: None,
    element_count: 3,
    element_begin: ELEMENTS.as_ptr(),
};
