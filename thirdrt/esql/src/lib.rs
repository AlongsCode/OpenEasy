//! 统一数据库支持库（esql）入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libesql_static.a` 同源编译）。
//!
//! - 跨平台支持 SQLite / MySQL / PostgreSQL 统一连接池（基于 SQLx 0.8 + Tokio + Rustls Ring）
//! - 参数化防 SQL 注入执行与查询，自动适配 `?` / `$1,$2` 占位符
//! - 深度集成 `@异步` / `@可错误` 协程运行时
//! - 通过 `ArgState::RECEIVE_STRUCT_DESC` 实现零样板结构体与结构体数组 ORM 映射
//! - 通过 `AttrSchema v2` `hook_cmd_slot` 在启动期免注册收集 `@数据表`，驱动 `自动迁移()`
//! - v1.1 生产级增强：版本化 SQL 迁移目录（SHA-256 防篡改）、慢 SQL 监控环形缓冲区、安全动态 `SQL查询构造器`

pub mod attr_schema;
pub mod commands;
pub mod constants;
pub mod dialect;
pub mod migration;
pub mod orm;
pub mod pool;
pub mod query_builder;
pub mod runtime;
pub mod types;
pub mod value;

fn esql_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        runtime::mark_shutdown();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

edk::edk_scaffold_library! {
    notify_name: "esql_ProcessNotifyLib",
    guid: "c9a3f7624e1b4d85a7291f0b63e8c403",
    name: "统一数据库支持库",
    version: (1, 1, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台统一异步关系型数据库支持库（SQLite / MySQL / PostgreSQL）：自动按连接串识别驱动与连接池，提供参数化防注入 SQL 执行与 JSON 查询、@异步/@可错误 协程接口、ACID 事务（析构自动回滚）、零样板结构体/结构体数组 ORM 映射、@数据表 自动建表、版本化 SQL 目录迁移（SHA-256 防篡改）、慢 SQL 监控与安全动态 SQL查询构造器。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw()),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: ["ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "crypt32.lib"],
    categories: (1, "0000统一数据库\0"),
    commands: commands::COMMANDS,
    constants: constants::CONSTANTS,
    data_types: types::TYPES,
    on_notify: esql_on_notify,
}

#[cfg(test)]
mod tests;
