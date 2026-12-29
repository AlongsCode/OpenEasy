//! 统一数据库支持库（esql）扩展属性元数据表（NotifyLib::NAS_GET_ATTR_SCHEMA = 1040, ABI v2）。
//!
//! 声明 `@数据表`（通过 `hook_cmd_slot = ENTITY_REGISTER_SLOT` 在启动期免注册收集
//! `ReflectStructDesc`，驱动 `自动迁移()`）以及成员级 ORM 映射属性：
//! `@列名`、`@主键`、`@自增`、`@非空`、`@唯一`、`@忽略列`。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_hook_flags, attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind,
    AttrSchemaItem, AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION, NO_HOOK_CMD_SLOT,
};

/// 隐藏启动期实体注册命令 `_数据库实体注册` 在 `commands::COMMANDS` 中的固定槽位索引。
pub const ENTITY_REGISTER_SLOT: i32 = 34;

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_ORM: *const c_char = cstr("数据库ORM映射\0".as_bytes());

pub static ATTR_ITEMS: [AttrSchemaItem; 7] = [
    AttrSchemaItem {
        name_utf8: cstr("数据表\0".as_bytes()),
        alias_utf8: cstr("sql_table\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("将自定义数据类型登记为数据库表实体（留空默认取结构体名称）；启动期由编译器自动注册，供 数据库连接池.自动迁移() 建表。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::DATA_TYPE,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: ENTITY_REGISTER_SLOT,
        hook_flags: attr_hook_flags::STARTUP_REGISTER | attr_hook_flags::COLLECT_STRUCT,
    },
    AttrSchemaItem {
        name_utf8: cstr("列名\0".as_bytes()),
        alias_utf8: cstr("sql_column\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("覆盖结构体成员对应的数据库列名（留空默认取成员名）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("主键\0".as_bytes()),
        alias_utf8: cstr("sql_pk\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("标注当前成员为主键列（建表生成 PRIMARY KEY，且供 更新结构 生成 WHERE 主键条件防全表误更新）。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("自增\0".as_bytes()),
        alias_utf8: cstr("sql_autoinc\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("标注自增主键列：建表按方言生成 AUTOINCREMENT / AUTO_INCREMENT / BIGSERIAL；插入结构时自动跳过值为 0 的自增列并回填新 ID。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("非空\0".as_bytes()),
        alias_utf8: cstr("sql_notnull\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("建表迁移时为该列添加 NOT NULL 非空约束。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("唯一\0".as_bytes()),
        alias_utf8: cstr("sql_unique\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("建表迁移时为该列添加 UNIQUE 唯一约束。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("忽略列\0".as_bytes()),
        alias_utf8: cstr("sql_ignore\0".as_bytes()),
        group_utf8: GRP_ORM,
        doc_utf8: cstr("ORM 映射与建表迁移跳过该结构体成员。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::MEMBER,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
];

static ATTR_TABLE: AttrSchemaTable = AttrSchemaTable {
    abi_version: ATTR_SCHEMA_ABI_VERSION,
    struct_size: core::mem::size_of::<AttrSchemaTable>() as u32,
    namespace_utf8: cstr("统一数据库支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
    item_size: core::mem::size_of::<AttrSchemaItem>() as u32,
    reserved: 0,
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE as *const AttrSchemaTable
}
