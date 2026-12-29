//! Protobuf 支持库（eproto v1.0）扩展属性元数据表（`NotifyLib::NAS_GET_ATTR_SCHEMA = 1040`）。
//!
//! 导出 4 个 Protobuf 专属扩展属性，驱动 `easycl` 静态反射编解码（`PB编码结构`/`PB解码到结构`）
//! 及 IDE 属性补全、类型校验与 `.proto` 代码生成联动。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind, AttrSchemaItem,
    AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION, NO_HOOK_CMD_SLOT,
};

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_PB: *const c_char = cstr("Protobuf\0".as_bytes());

static ATTR_ITEMS: [AttrSchemaItem; 4] = [
    AttrSchemaItem {
        name_utf8: cstr("字段号\0".as_bytes()),
        alias_utf8: cstr("pb_tag\0".as_bytes()),
        group_utf8: GRP_PB,
        doc_utf8: cstr("指定该自定义数据类型成员对应的 Protobuf 字段编号（1..=536870911）；未标注时按成员 1 基顺序回退。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::INT,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REQUIRED | attr_schema_flags::POSITIVE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("PB类型\0".as_bytes()),
        alias_utf8: cstr("pb_type\0".as_bytes()),
        group_utf8: GRP_PB,
        doc_utf8: cstr("覆盖成员的默认 Protobuf 线编码类型（如 sint32/sint64 ZigZag 编码或 fixed32/fixed64 定长编码）。\0".as_bytes()),
        default_value_utf8: cstr("自动\0".as_bytes()),
        enum_options_utf8: cstr(
            "自动|varint|sint32|sint64|fixed32|fixed64|sfixed32|sfixed64|bytes|string\0"
                .as_bytes(),
        ),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::ENUM,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("忽略PB\0".as_bytes()),
        alias_utf8: cstr("pb_ignore\0".as_bytes()),
        group_utf8: GRP_PB,
        doc_utf8: cstr("为真时在 PB编码结构 与 PB解码到结构 过程中自动跳过该成员。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("PB包名\0".as_bytes()),
        alias_utf8: cstr("pb_package\0".as_bytes()),
        group_utf8: GRP_PB,
        doc_utf8: cstr("标注该自定义数据类型所属的 Protobuf 包名（如 demo.v1）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::DATA_TYPE,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
];

static ATTR_TABLE: AttrSchemaTable = AttrSchemaTable {
    abi_version: ATTR_SCHEMA_ABI_VERSION,
    struct_size: core::mem::size_of::<AttrSchemaTable>() as u32,
    namespace_utf8: cstr("Protobuf支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
    item_size: core::mem::size_of::<AttrSchemaItem>() as u32,
    reserved: 0,
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE as *const AttrSchemaTable
}
