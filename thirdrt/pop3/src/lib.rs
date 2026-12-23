//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

pub mod commands;
pub mod constants;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "pop3_ProcessNotifyLib",
    guid: "6639134E82344637A71AB1D6B70C2051",
    name: "邮件接收支持库",
    version: (2, 0, 1),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: " 本支持库实现了对邮件接收的支持。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000邮件接收\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}

mod client;
mod dispatch;
mod mail;
mod output;
use dispatch::dispatch;
