//! 互联网支持库入口与元数据注册（槽位 0..=24 兼容原版，25..=324 为现代互联网、原生 HTTP/2 gRPC、OpenAPI 3.0.3 与 Redis 分布式 Session/限流扩展能力）。

pub mod attr_schema;
pub mod cache;
pub mod commands;
pub mod constants;
pub mod cron_sched;
pub mod crypto;
pub mod ftp_client;
pub mod ftp_server;
pub mod grpc;
pub mod html_parser;
pub mod http_client;
pub mod http_server;
pub mod legacy;
pub mod openapi;
pub mod redis_store;
pub mod runtime;
pub mod smtp_client;
pub mod types;
pub mod ws_client;
pub mod ws_server;

fn internet_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        legacy::shutdown();
        runtime::mark_shutdown();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "internet_ProcessNotifyLib",
    guid: "707ca37322474f6ca841f0e224f4b620",
    name: "互联网支持库",
    version: (3, 2, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台互联网支持库（v3.2）：完整保留原版互联网支持库 25 个 SMTP/HTTP/FTP/拨号命令槽位，内置现代全栈 HTTP/1.1+HTTP/2+HTTPS 服务器与客户端、OpenAPI 3.0.3 自动规范生成与零外链离线交互文档、Redis 分布式 Session 与分布式令牌桶限流（支持断线优雅降级）、原生 HTTP/2 gRPC 服务端与客户端（支持 h2c/TLS h2、零样板 Protobuf 结构体编解码与 @gRPC服务/@gRPC方法 启动期免注册自动挂载）、SSE 流式推送、静态文件（ETag/Range）、CORS/Session/Gzip/限流、WebSocket 服务端与客户端（ws/wss）、无锁内存缓存、Cron 定时任务、现代密码学（AES-GCM/RSA/JWT）、HTML5 CSS3 解析器、异步 SMTP/FTP 客户端与嵌入式 FTP 服务器，深度集成属性路由（@GET/@POST/@中间件）与核心库 @异步/@可错误 协程运行时。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "crypt32.lib", "iphlpapi.lib", "rasapi32.lib"],
    categories: (3, "0000邮件发送\00000HTTP及FTP操作\00000拨号上网\0"),
    commands: EXPORTED_COMMANDS,
    constants: constants::CONSTANTS,
    data_types: EXPORTED_TYPES,
    on_notify: internet_on_notify,
}

#[cfg(test)]
mod tests;
