//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod theme;
pub mod commands;
pub mod constants;
pub mod types;

edk::edk_scaffold_library! {
    notify_name: "xplib_ProcessNotifyLib",
    guid: "C8DC5E2D48DB4967B7FDDB6E6816E454",
    name: "XP风格界面库",
    version: (2, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本支持库实现XP风格界面，请注意本支持库不能在Windows 95系统下使用",
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)88995831",
    fax: "+86(0411)88995834",
    email: "service@dywt.com.cn",
    home_page: "http://dywt.com.cn",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000XP风格界面\0"),
    on_notify: theme::notify,
    commands: commands::COMMANDS,
    constants: constants::CONSTANTS,
}
