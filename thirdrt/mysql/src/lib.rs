//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

pub mod commands;
pub mod constants;
pub mod proto;
pub mod runtime;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "mysql_ProcessNotifyLib",
    guid: "7F54B9CE8887428dBA9CEEB94CEF4C72",
    name: "MySQL支持库",
    version: (3, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本支持库实现对MySQL数据库的支持，在使用本支持库前请学习MySQL相关知识，如果出错可以通过“取错误文本()”查看出错信息。从易语言5.0开始本库有内部调整，请对照命令说明检查“断开Mysql”“释放记录集”相关代码，确认代码书法无误。",
    state: edk::abi::LibState(edk::abi::LibState::IS_DB_LIB.raw() | edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000MySql操作\0"),
    commands: EXPORTED_COMMANDS,
    constants: constants::CONSTANTS,
    data_types: EXPORTED_TYPES,
}
