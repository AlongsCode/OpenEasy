//! 可观测性支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libeobs_static.a` 同源编译）。

pub mod commands;
pub mod logger;
pub mod metrics;
pub mod runtime;
pub mod types;

#[cfg(test)]
mod tests;

fn eobs_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        logger::shutdown_all_loggers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "eobs_ProcessNotifyLib",
    guid: "b4d7c2905f3a4e189a6c8e2d1b7f4a04",
    name: "可观测性支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台可观测性支持库（v1.0）：提供结构化滚动日志记录器（JSON/文本、有界通道后台写盘、按天与按大小滚动清理、线程级 trace_id 自动注入）以及无锁并发 Prometheus 指标注册表（Counter/Gauge/Histogram、Prometheus 0.0.4 文本导出直挂 /metrics、原生 JSON 快照导出）。",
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
        "advapi32.lib"
    ],
    categories: (1, "0000可观测性\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: eobs_on_notify,
}
