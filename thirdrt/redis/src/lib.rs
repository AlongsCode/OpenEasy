//! Redis 支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libredis_static.a` 同源编译）。

pub mod attr_schema;
pub mod client;
pub mod commands;
pub mod conn;
#[cfg(test)]
pub mod mock_server;
pub mod pubsub;
pub mod resp;
pub mod runtime;
pub mod struct_codec;
pub mod types;
pub mod url;

fn redis_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        pubsub::shutdown_all_auto_subscribers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "redis_ProcessNotifyLib",
    guid: "d2b8e5417a9c40f3b6182c9e50a4f302",
    name: "Redis支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台异步 Redis 支持库（v1.0）：纯 Rust RESP2/RESP3 异步协议引擎 + TLS (rediss://) + 自动重连连接池 + 单 RTT Pipeline + 分布式锁，深度集成 edk::tokio_rt、@异步/@可错误 协程、ArgState::RECEIVE_STRUCT_DESC 零样板结构体直存（@Redis前缀）以及 AttrSchema v2 hook_cmd_slot 驱动的 @订阅频道 启动期免注册自动订阅。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: [
        "ws2_32.lib",
        "userenv.lib",
        "bcrypt.lib",
        "ntdll.lib",
        "synchronization.lib",
        "advapi32.lib",
        "crypt32.lib"
    ],
    categories: (1, "0000Redis客户端\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: redis_on_notify,
}


#[cfg(test)]
mod tests;
