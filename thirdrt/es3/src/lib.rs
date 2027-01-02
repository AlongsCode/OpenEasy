//! 对象存储支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libes3_static.a` 共用同一套源码构建）。

pub mod client;
pub mod commands;
pub mod sigv4;
pub mod types;
pub mod xml;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "es3_ProcessNotifyLib",
    guid: "a8e1f4536b2c4d978c4a1d5e9f3b2c05",
    name: "对象存储支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台 S3 v4 兼容对象存储支持库（v1.0）：纯 Rust AWS SigV4 签名与预签名引擎，兼容 AWS S3 / 阿里云 OSS / 腾讯云 COS / 华为云 OBS / 七牛云 / Cloudflare R2 / MinIO，支持 Path-Style 与 Virtual-Hosted-Style、同步与 @异步/@可错误 协程接口、大文件自动分片上传（异常自动 Abort）及流式下载。",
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
    categories: (1, "0000对象存储\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}


#[cfg(test)]
mod tests;
