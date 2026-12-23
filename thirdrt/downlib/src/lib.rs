//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。

mod ftp;
mod task;
mod runtime;
pub mod commands;
pub mod constants;
pub mod types;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);

edk::edk_scaffold_library! {
    notify_name: "downlib_ProcessNotifyLib",
    guid: "80CF4A6B3E09425bA57935A3A0E4C473",
    name: "网络传送支持库",
    version: (3, 2, 0),
    rq_sys_ver: (6, 0),
    explain: "本支持库实现对多种协议断点续传下载与FTP上传的支持，并提供了丰富的设置方式。当前版本支持HTTP、FTP、MMS多线程下载及断点续传，以及对RTSP协议的单线程下载及断点续传。用户可以根据各自的主机及网络情况进行设置，本支持库可以运行在linux下，详细情况参见例程。注意：当前版本使用了映射文件模式，并且是一次全部映射的方法，所以最大传送不超过一次映射文件的长度。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大连大有吴涛易语言软件开发有限公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib","crypt32.lib","iphlpapi.lib"],
    categories: (1, "0000全局命令\0"),
    commands: EXPORTED_COMMANDS,
    init_commands: commands::init_text_defaults,
    data_types: types::TYPES,
    init_types: types::init_text_defaults,
}
