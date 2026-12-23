//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod archive;
pub mod commands;
#[cfg(windows)]
mod component;
pub mod constants;
pub mod types;

edk::edk_scaffold_library! {
    notify_name: "ecompress_ProcessNotifyLib",
    guid: "7B68736E818E41c5A28B0AE4D43C128C",
    name: "压缩解压支持库",
    version: (2, 2, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "本库用来压缩/解压缩文件，目前支持.zip格式。本库可以解压缩用WINZIP或者WINRAR等压缩软件生成的.zip文件,同时用本库压缩的.zip文件也可以被其他压缩软件使用",
    state: edk::abi::lib_os(edk::abi::OsFlag::ALL),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (1, "0000全局设置\0"),
    commands: commands::COMMANDS,
    data_types: types::TYPES,
}
