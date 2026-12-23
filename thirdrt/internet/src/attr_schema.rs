//! 互联网扩展支持库（enet）的扩展属性元数据表（NotifyLib::NAS_GET_ATTR_SCHEMA = 1040）。
//!
//! 供 IDE（AlGUI 代码提示/下拉枚举/悬停文档）与编译器（路由自动装配、参数自动绑定）共享同一份契约。

use core::ffi::c_char;
use core::ptr;

use edk::abi::{
    attr_origin, attr_schema_flags, attr_target_mask, attr_value_kind, AttrSchemaItem,
    AttrSchemaTable, ATTR_SCHEMA_ABI_VERSION,
};

const fn cstr(s: &'static [u8]) -> *const c_char {
    s.as_ptr() as *const c_char
}

const GRP_ROUTE: *const c_char = cstr("HTTP路由\0".as_bytes());
const GRP_BIND: *const c_char = cstr("请求参数绑定\0".as_bytes());

static ATTR_ITEMS: [AttrSchemaItem; 14] = [
    // ---- 子程序（Handler）级 HTTP 路由属性 ----
    AttrSchemaItem {
        name_utf8: cstr("请求方法\0".as_bytes()),
        alias_utf8: cstr("Method\0".as_bytes()),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("声明 HTTP 路由的请求方法，需配合 @请求路由 使用。\0".as_bytes()),
        default_value_utf8: cstr("GET\0".as_bytes()),
        enum_options_utf8: cstr("GET|POST|PUT|DELETE|PATCH|HEAD|OPTIONS|ANY\0".as_bytes()),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ENUM,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("请求路由\0".as_bytes()),
        alias_utf8: cstr("Route\0".as_bytes()),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("声明 HTTP 路由路径模板，支持 :id 路径参数与 * 通配符（如 /api/user/:id），支持同一子程序挂多个路由。\0".as_bytes()),
        default_value_utf8: cstr("/\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("GET\0".as_bytes()),
        alias_utf8: ptr::null(),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("GET 请求路由快捷声明，可与 POST/PUT/DELETE 或多个 GET 叠加在同一子程序上。\0".as_bytes()),
        default_value_utf8: cstr("/\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("POST\0".as_bytes()),
        alias_utf8: ptr::null(),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("POST 请求路由快捷声明，可与 GET/PUT/DELETE 或多个 POST 叠加在同一子程序上。\0".as_bytes()),
        default_value_utf8: cstr("/\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("PUT\0".as_bytes()),
        alias_utf8: ptr::null(),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("PUT 请求路由快捷声明，可与其它路由属性叠加在同一子程序上。\0".as_bytes()),
        default_value_utf8: cstr("/\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("DELETE\0".as_bytes()),
        alias_utf8: ptr::null(),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("DELETE 请求路由快捷声明，可与其它路由属性叠加在同一子程序上。\0".as_bytes()),
        default_value_utf8: cstr("/\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("路由标签\0".as_bytes()),
        alias_utf8: cstr("RouteTag\0".as_bytes()),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("为路由附加分组或权限标签（可重复添加多个）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    AttrSchemaItem {
        name_utf8: cstr("中间件\0".as_bytes()),
        alias_utf8: cstr("Middleware\0".as_bytes()),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("声明该路由或程序集前置执行的中间件名称（可重复）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::HANDLER | attr_target_mask::ASSEMBLY | attr_target_mask::CLASS,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::REPEATABLE,
    },
    // ---- 程序集 / 类级前缀属性 ----
    AttrSchemaItem {
        name_utf8: cstr("路由前缀\0".as_bytes()),
        alias_utf8: cstr("RoutePrefix\0".as_bytes()),
        group_utf8: GRP_ROUTE,
        doc_utf8: cstr("为当前程序集或类内所有路由子程序自动添加统一 URL 前缀。\0".as_bytes()),
        default_value_utf8: cstr("/api\0".as_bytes()),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::ASSEMBLY | attr_target_mask::CLASS,
        value_kind: attr_value_kind::ROUTE_PATH,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
    // ---- 参数（Param）级请求数据自动绑定属性 ----
    AttrSchemaItem {
        name_utf8: cstr("路径参数\0".as_bytes()),
        alias_utf8: cstr("PathParam\0".as_bytes()),
        group_utf8: GRP_BIND,
        doc_utf8: cstr("将 URL 路径占位符 :name 自动绑定并转换为当前参数类型（留空则按参数名匹配）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::PARAM,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
    AttrSchemaItem {
        name_utf8: cstr("查询参数\0".as_bytes()),
        alias_utf8: cstr("QueryParam\0".as_bytes()),
        group_utf8: GRP_BIND,
        doc_utf8: cstr("将 URL 查询串 ?key=val 自动绑定并转换为当前参数类型（留空则按参数名匹配）。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::PARAM,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
    AttrSchemaItem {
        name_utf8: cstr("请求头\0".as_bytes()),
        alias_utf8: cstr("Header\0".as_bytes()),
        group_utf8: GRP_BIND,
        doc_utf8: cstr("将指定 HTTP 请求头（大小写无关）自动绑定到当前参数。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::PARAM,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
    AttrSchemaItem {
        name_utf8: cstr("Cookie\0".as_bytes()),
        alias_utf8: ptr::null(),
        group_utf8: GRP_BIND,
        doc_utf8: cstr("将指定 HTTP Cookie 字段自动绑定到当前参数。\0".as_bytes()),
        default_value_utf8: ptr::null(),
        enum_options_utf8: ptr::null(),
        target_mask: attr_target_mask::PARAM,
        value_kind: attr_value_kind::STRING,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
    AttrSchemaItem {
        name_utf8: cstr("请求体\0".as_bytes()),
        alias_utf8: cstr("Body\0".as_bytes()),
        group_utf8: GRP_BIND,
        doc_utf8: cstr("将 HTTP 请求体绑定到当前参数（支持文本/字节集/JSON/自定义结构体自动反序列化）。\0".as_bytes()),
        default_value_utf8: cstr("真\0".as_bytes()),
        enum_options_utf8: cstr("真|假\0".as_bytes()),
        target_mask: attr_target_mask::PARAM,
        value_kind: attr_value_kind::BOOL,
        origin: attr_origin::LIBRARY_EXTENSION,
        flags: attr_schema_flags::NONE,
    },
];

static ATTR_TABLE: AttrSchemaTable = AttrSchemaTable {
    abi_version: ATTR_SCHEMA_ABI_VERSION,
    struct_size: core::mem::size_of::<AttrSchemaTable>() as u32,
    namespace_utf8: cstr("互联网扩展支持库\0".as_bytes()),
    count: ATTR_ITEMS.len() as u32,
    items: ATTR_ITEMS.as_ptr(),
};

pub fn attr_schema_table() -> *const AttrSchemaTable {
    &ATTR_TABLE
}
