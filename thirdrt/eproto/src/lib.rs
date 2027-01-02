//! Protobuf 支持库（`eproto`）入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `.a` 同源编译）。
//!
//! 零 Tokio 依赖、纯 Rust 实现标准 Protobuf（proto2/proto3）wire-format 编解码、
//! `PB消息` 动态消息对象以及基于 `ArgState::RECEIVE_STRUCT_DESC` 的零样板静态反射编解码。

pub mod attr_schema;
pub mod commands;
pub mod runtime;
pub mod struct_codec;
pub mod types;
pub mod wire;

#[cfg(test)]
mod tests;

fn eproto_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "eproto_ProcessNotifyLib",
    guid: "e7f4a2198c3d4b6ea10592f834c6d701",
    name: "Protobuf支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台零依赖 Protobuf（proto2/proto3）支持库：提供动态 PB消息 容器、标准线格式校验以及基于静态反射与 @字段号/@PB类型/@忽略PB/@PB包名 扩展属性的零样板结构体直接编解码。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    email: "dev@openeasy.org",
    home_page: "https://openeasy.org",
    depend_libs: ["ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "advapi32.lib"],
    categories: (1, "0000Protobuf编解码\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: eproto_on_notify,
}
