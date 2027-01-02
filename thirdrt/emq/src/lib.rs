//! 消息队列支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libemq_static.a` 共用同一套源码构建）。
//!
//! 纯 Rust NATS Core + JetStream 异步消息队列支持库：
//! - 完整 NATS 线协议（`INFO`/`CONNECT`/`PING`/`PONG`/`PUB`/`HPUB`/`SUB`/`UNSUB`/`MSG`/`HMSG`/`+OK`/`-ERR`）；
//! - TLS / STARTTLS / 自定义 CA 与 mTLS（`nats://`、`tls://`、`nats+tls://`），自动断线重连与订阅恢复；
//! - JetStream 持久化流、幂等去重发布（`Nats-Msg-Id`）、持久化消费者与显式 `+ACK`/`-NAK`/`+TERM`/`+WPI`；
//! - AttrSchema v2 `hook_cmd_slot` 驱动的 `@消费队列` / `@消费组` / `@消费流` 启动期免注册自动消费。

pub mod attr_schema;
pub mod client;
pub mod commands;
pub mod consumer;
pub mod jetstream;
pub mod protocol;
pub mod types;

fn emq_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        consumer::shutdown_all_auto_consumers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "emq_ProcessNotifyLib",
    guid: "95c6b8147d0e4a62b3e94f7a2c8d1e06",
    name: "消息队列支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台纯 Rust NATS Core + JetStream 异步消息队列支持库（v1.0）：支持 TLS/mTLS、自动重连与订阅恢复、Core Pub/Sub 与队列组、收件箱请求-回复、JetStream 持久化流与 Nats-Msg-Id 去重发布、显式 +ACK/延迟 -NAK/+TERM/+WPI，以及 AttrSchema v2 hook_cmd_slot 驱动的 @消费队列/@消费组/@消费流 免注册自动消费。",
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
    categories: (1, "0000消息队列\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: emq_on_notify,
}

#[cfg(test)]
mod tests;
