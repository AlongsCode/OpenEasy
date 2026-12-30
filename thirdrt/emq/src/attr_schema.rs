//! 消息队列支持库扩展属性 Schema v2 表（`NotifyLib::NAS_GET_ATTR_SCHEMA = 1040`）。
//!
//! 声明三个扩展属性：
//! 1. `@消费队列` (`mq_consumer`)：挂载在子程序上，通过 `hook_cmd_slot` 由 `easycl` 启动期免注册挂载到全局消费者路由表；
//! 2. `@消费组` (`mq_group`)：可选，挂载在子程序或程序集上，指定 NATS 队列组名或 JetStream 持久化消费者名称；
//! 3. `@消费流` (`mq_stream`)：可选，挂载在子程序或程序集上，指定 JetStream 流名称以启用持久化拉取与自动 ACK/NAK。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_hook_flags, attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind,
    AttrSchemaItem, AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION, NO_HOOK_CMD_SLOT,
};

use crate::commands::MQ_CONSUMER_HOOK_SLOT;

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_MQ: *const c_char = cstr("消息队列\0".as_bytes());

pub static ATTR_ITEMS: [AttrSchemaItem; 3] = [
    AttrSchemaItem {
        name_utf8: cstr("消费队列\0".as_bytes()),
        alias_utf8: cstr("mq_consumer\0".as_bytes()),
        group_utf8: GRP_MQ,
        doc_utf8: cstr(
            "声明消息队列自动消费主题（支持 NATS * 与 > 通配符），启动期免注册挂载；搭配 @消费组 启用负载均衡队列组，搭配 @消费流 启用 JetStream 持久化自动拉取与自动 +ACK/-NAK。支持同步、@异步 与 @可错误。\0"
                .as_bytes(),
        ),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED,
        hook_cmd_slot: MQ_CONSUMER_HOOK_SLOT,
        hook_flags: attr_hook_flags::STARTUP_REGISTER
            | attr_hook_flags::ALLOW_ASYNC
            | attr_hook_flags::ALLOW_FALLIBLE
            | attr_hook_flags::PASS_OWNER_ATTRS,
    },
    AttrSchemaItem {
        name_utf8: cstr("消费组\0".as_bytes()),
        alias_utf8: cstr("mq_group\0".as_bytes()),
        group_utf8: GRP_MQ,
        doc_utf8: cstr(
            "可选：指定 Core NATS 负载均衡队列组名，或在启用 @消费流 时作为 JetStream 持久化消费者名称（子程序级覆盖程序集级）。\0"
                .as_bytes(),
        ),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("消费流\0".as_bytes()),
        alias_utf8: cstr("mq_stream\0".as_bytes()),
        group_utf8: GRP_MQ,
        doc_utf8: cstr(
            "可选：指定 JetStream 持久化流名称；设置后自动消费将自动创建/复用持久化消费者并拉取消息，子程序成功返回自动 +ACK，@可错误失败自动 -NAK。\0"
                .as_bytes(),
        ),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY,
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
    namespace_utf8: cstr("消息队列支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
    item_size: core::mem::size_of::<AttrSchemaItem>() as u32,
    reserved: 0,
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE as *const AttrSchemaTable
}
