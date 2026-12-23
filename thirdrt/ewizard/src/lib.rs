//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod edits;
pub mod commands;
pub mod constants;
pub mod types;

edk::edk_scaffold_library! {
    notify_name: "ewizard_ProcessNotifyLib",
    guid: "F4252F5EB88342579B4E216FC410E5D7",
    name: "易向导支持库",
    version: (2, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本支持库用作支持易语言向导程序的开发",
    author: "大连大有吴涛易语言软件开发有限公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000易向导\0"),
    commands: commands::COMMANDS,
    data_types: types::TYPES,
}
