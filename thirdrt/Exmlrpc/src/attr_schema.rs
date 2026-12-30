//! 远程服务支持库（Exmlrpc v2.2）扩展属性元数据表（NotifyLib::NAS_GET_ATTR_SCHEMA = 1040）。
//!
//! 保持极简精炼：仅注册 4 个 eRPC 专属扩展属性（与 `gRPC服务` / `gRPC方法` 命名规范对齐），
//! 与核心语言内置属性（@异步 / @可错误）无缝配合。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind, AttrSchemaItem,
    AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION, NO_HOOK_CMD_SLOT,
};

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_RPC: *const c_char = cstr("eRPC远程服务\0".as_bytes());

static ATTR_ITEMS: [AttrSchemaItem; 4] = [
    AttrSchemaItem {
        name_utf8: cstr("eRPC服务\0".as_bytes()),
        alias_utf8: cstr("erpc_service\0".as_bytes()),
        group_utf8: GRP_RPC,
        doc_utf8: cstr("声明程序集或类内所有 @eRPC方法 的统一服务名前缀（如 user -> user.get）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::ASSEMBLY | attr_target_mask::CLASS,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("eRPC方法\0".as_bytes()),
        alias_utf8: cstr("erpc_method\0".as_bytes()),
        group_utf8: GRP_RPC,
        doc_utf8: cstr("将子程序暴露为声明式 eRPC 方法，自动按参数名绑定 JSON/结构体入参，支持 @异步 与 @可错误 自动回传错误帧。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("eRPC中间件\0".as_bytes()),
        alias_utf8: cstr("erpc_middleware\0".as_bytes()),
        group_utf8: GRP_RPC,
        doc_utf8: cstr("声明 eRPC 前置拦截器（填服务前缀/方法名/留空全局，或在程序集/方法上引用中间件子程序名），支持 @异步 与 @可错误。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY | attr_target_mask::CLASS,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
    AttrSchemaItem {
        name_utf8: cstr("eRPC事件\0".as_bytes()),
        alias_utf8: cstr("erpc_event\0".as_bytes()),
        group_utf8: GRP_RPC,
        doc_utf8: cstr("绑定远程服务生命周期事件（上线/断开/消息），无需手写回调函数指针，支持 @异步 与自动注入 RPC上下文。\0".as_bytes()),
        default_value_utf8: cstr("消息\0".as_bytes()),
        enum_options_utf8: cstr("上线|断开|消息\0".as_bytes()),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ENUM,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
        hook_cmd_slot: NO_HOOK_CMD_SLOT,
        hook_flags: 0,
    },
];

static ATTR_TABLE: AttrSchemaTable = AttrSchemaTable {
    abi_version: ATTR_SCHEMA_ABI_VERSION,
    struct_size: core::mem::size_of::<AttrSchemaTable>() as u32,
    namespace_utf8: cstr("远程服务支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
    item_size: core::mem::size_of::<AttrSchemaItem>() as u32,
    reserved: 0,
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE as *const AttrSchemaTable
}
