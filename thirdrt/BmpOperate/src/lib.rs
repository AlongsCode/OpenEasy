//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod abi_adapter;
mod bitmap;

pub mod commands;
pub mod constants;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "bmpoperate_ProcessNotifyLib",
    guid: "42305932-06E6-47a5-AC79-8BDCDC58DF61",
    name: "位图操作支持库",
    version: (2, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (6, 0),
    explain: "该支持库实现了对位图（*.bmp）文件数据的操作。",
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
    categories: (1, "0000全局命令\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}

#[cfg(test)]
mod basic_test;
