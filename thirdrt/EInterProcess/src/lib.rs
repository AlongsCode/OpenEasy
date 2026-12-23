//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod bridge;
#[cfg(windows)]
#[path = "windows.rs"]
mod os;
#[cfg(any(target_os = "linux", target_os = "android"))]
#[path = "linux.rs"]
mod os;
mod registry;

pub mod commands;
pub mod constants;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "einterprocess_ProcessNotifyLib",
    guid: "FC8D8B0C3B5A44e78572B3FED401E9CA",
    name: "进程通讯支持库",
    version: (2, 0, 0),
    rq_sys_ver: (3, 8),
    rq_krnl_ver: (3, 8),
    explain: "提供进程之间通讯的几种方式",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "OpenEasy",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000命名管道\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}
