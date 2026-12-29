//! Redis 支持库扩展属性 Schema v2 表（`NotifyLib::NAS_GET_ATTR_SCHEMA = 1040`）。
//!
//! 声明两个扩展属性：
//! 1. `@订阅频道` (`redis_subscribe`)：挂载在子程序上，通过 `hook_cmd_slot` 由 `easycl` 启动期免注册挂载到全局订阅路由表；
//! 2. `@Redis前缀` (`redis_prefix`)：挂载在自定义数据类型上，供 `置结构` / `取到结构` 自动拼接键前缀。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_hook_flags, attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind,
    AttrSchemaItem, AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION, NO_HOOK_CMD_SLOT,
};

use crate::commands::HOOK_REGISTER_CMD_SLOT;

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_PUBSUB: *const c_char = cstr("Redis订阅\0".as_bytes());
const GRP_CACHE: *const c_char = cstr("Redis缓存\0".as_bytes());

pub static ATTR_ITEMS: [AttrSchemaItem; 2] = [
    AttrSchemaItem {
        name_utf8: cstr("订阅频道\0".as_bytes()),
        alias_utf8: cstr("redis_subscribe\0".as_bytes()),
        group_utf8: GRP_PUBSUB,
        doc_utf8: cstr(
            "声明 Redis Pub/Sub 自动订阅频道或通配符模式（含 */? 自动走 PSUBSCRIBE），启动期免注册挂载；目标子程序接收 (频道: 文本型, 消息: 文本型)，支持同步与 @异步 / @可错误。\0"
                .as_bytes(),
        ),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED,
        hook_cmd_slot: HOOK_REGISTER_CMD_SLOT,
        hook_flags: attr_hook_flags::STARTUP_REGISTER
            | attr_hook_flags::ALLOW_ASYNC
            | attr_hook_flags::ALLOW_FALLIBLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("Redis前缀\0".as_bytes()),
        alias_utf8: cstr("redis_prefix\0".as_bytes()),
        group_utf8: GRP_CACHE,
        doc_utf8: cstr(
            "声明自定义数据类型在 置结构 / 取到结构 时的默认 Redis 键前缀（如 \"user:\" 或 \"session\"），键未含该前缀时自动拼接。\0"
                .as_bytes(),
        ),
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
    namespace_utf8: cstr("Redis支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
    item_size: core::mem::size_of::<AttrSchemaItem>() as u32,
    reserved: 0,
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE as *const AttrSchemaTable
}
