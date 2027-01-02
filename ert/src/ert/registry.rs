use crate::{commands, constants, ert, types};

#[cfg(all(target_os = "linux", feature = "static-lib"))]
#[no_mangle]
pub extern "C" fn ert_static_lib_info() -> *const edk::abi::LibInfo {
    edk_lib_info()
}

/// ERT Win32 + Linux command slots that are desktop-only or stubbed on Android
/// (`cfg(target_os = "linux")` is false on `target_os = "android"`), and therefore
/// must NOT be promoted to `CommandState::OS_ANDROID`.
pub(crate) const ANDROID_EXCLUDED_SLOTS: &[usize] = &[
    133, // 置现行时间 (datetime::set_local_time -> stub false)
    134, // 取磁盘总空间 (file_io::disk::disk_space_kb -> stub -1)
    135, // 取磁盘剩余空间 (file_io::disk::disk_space_kb -> stub -1)
    136, // 取磁盘卷标 (file_io::disk::get_disk_label -> stub "")
    137, // 置磁盘卷标 (file_io::disk::set_disk_label -> stub false)
    148, // 寻找文件 (file_io::disk::dir_find & core_app::krnl_dir -> stub ""/null)
    152, // 置文件属性 (file_io::disk::set_file_attr -> stub false)
    176, // 运行 (file_io::sys::run_process -> stub false)
    198, // 暂停 (fn_stop -> no-op on Android)
    433, // 取硬盘特征字 (fn_get_h_disk_code -> stub 0)
    434, // 取主机名 (file_io::net::get_host_name -> stub "")
    435, // 通信测试 (file_io::net::ping -> stub -1)
    445, // 转换为主机名 (file_io::net::ip_to_host_name -> stub "")
    446, // 转换为IP地址 (file_io::net::host_name_to_ip -> stub "")
    625, // DLL命令调用转向 (fn_set_dll_cmd_inf & core_app::redirect_library -> stub false)
    656, // 置入代码 (x86-only inline machine code, unsupported on Android)
    672, // 宏 (Windows compile plugin DLL, unsupported on Android)
    675, // 取最后错误 (file_io::sys::get_last_error -> stub 0)
    678, // 运行控制台程序 (fn_run_console_app -> stub false)
];

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands_except(commands::COMMANDS, ANDROID_EXCLUDED_SLOTS);

edk::edk_scaffold_library! {
    notify_name: "ert_ProcessNotifyLib",
    guid: "87258059a3ac402492c639ed2c6c1fa3",
    name: "Easy Runtime",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "OpenEasy 公共运行时",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw() | 1),
    author: "OpenEasy contributors",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    // Windows 静态链接时 Rust std (SystemFunction036) 与 mimalloc-sys (OpenProcessToken/AdjustTokenPrivileges)
    // 仍需 advapi32.lib；ERT 本身不含任何注册表或 Win32 UI 命令/绑定。
    depend_libs: ["ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib"],
    categories: (23, "0001流程控制\00014算术运算\00005逻辑比较\00015位运算\00002变量操作\00000数组操作\00000环境存取\00000拼音处理\00000文本操作\00000字节集操作\00000数值转换\00000时间操作\00000磁盘操作\00000文件读写\00000系统处理\00000媒体播放\00000程序调试\00000其他\00021数据库\00000网络通信\00000易向导\00000控制台操作\00000易包\0"),
    commands: EXPORTED_COMMANDS,
    constants: constants::CONSTANTS,
    data_types: types::TYPES,
    init_types: types::init_text_defaults,
    on_notify: ert::on_notify,
}
