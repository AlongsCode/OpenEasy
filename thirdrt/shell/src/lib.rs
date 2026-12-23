//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

pub mod commands;
pub mod constants;
mod file_operations;
mod platform;
pub mod types;

edk::edk_scaffold_library! {
    notify_name: "shell_ProcessNotifyLib",
    guid: "52F260023059454187AF826A3C07AF2A",
    name: "操作系统界面功能支持库",
    version: (3, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本支持库封装了Windows操作系统用户界面中的常用功能",
    state: edk::abi::LibState::NONE,
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)88995831",
    fax: "+86(0411)88995834",
    email: "service@dywt.com.cn",
    home_page: "http://dywt.com.cn",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["shell32.lib", "ole32.lib", "user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (3, "0000快捷方式操作\00000文件操作\00000杂类\0"),
    commands: commands::COMMANDS,
    constants: constants::CONSTANTS,
}
