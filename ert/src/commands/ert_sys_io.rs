//! 系统环境、进程执行、网络与配置项 EDK 命令描述符。
//!
//! 磁盘与文件 I/O 描述符位于 `ert_sys_io_fs.rs`，控制台/内存/调试描述符位于 `ert_sys_io_dbg.rs`，
//! 具体实现与单元测试位于 `src/commands/ert_sys_io/`。

use edk::abi::*;
use super::ert_sys_io_impl::{self as imp, dir_ops, process_env};
use super::OS_WL;

#[allow(unused_imports)]
pub(crate) use imp::{
    alloc_runtime_mem, format_console_args, format_trace_line, free_runtime_mem,
    is_verify_zero_value, write_console_stream,
};
#[allow(unused_imports)]
pub use super::ert_sys_io_dbg::*;
#[allow(unused_imports)]
pub use super::ert_sys_io_fs::*;

#[edk::edk_cmd(
    name = "结束", eg = "end", state = CommandState(OS_WL.raw() | CommandState::OS_UNIX.raw()), reserved = 15, symbol = "krnln_end", const_name = END,
    explain = "本命令结束当前易程序的运行"
)]
pub fn end() { process_env::exit_program(); }

edk::edk_raw_cmd! {
    const_name: FN_GET_CMD_LINE, entry_name: fn_get_cmd_line, name: "取命令行", eg: "GetCmdLine",
    explain: "本命令可以取出在启动易程序时附加在其可执行文件名后面的所有以空格分隔的命令行文本段",
    category: 7, state: OS_WL, symbol: "krnln_fnGetCmdLine",
    args: [edk::edk_arg!("存放被取回命令行文本的数组变量", SDT_TEXT, ArgState::RECEIVE_VAR_ARRAY, "在命令执行完毕后，本变量数组内被顺序填入在启动易程序时附加在其可执行文件名后面的以空格分隔的命令行文本段。变量数组内原有数据被全部销毁，变量数组的维数被自动调整为命令行文本段数")],
    fn: process_env::get_cmd_line,
}

#[edk::edk_cmd(
    name = "取运行目录", eg = "GetRunPath", category = 7, state = OS_WL, symbol = "krnln_fnGetRunPath", const_name = FN_GET_RUN_PATH,
    explain = "取当前被执行的易程序文件所处的目录"
)]
pub fn fn_get_run_path() -> &'static str { crate::runtime::core_app::run_directory() }

#[edk::edk_cmd(
    name = "取执行文件名", eg = "GetRunFileName", category = 7, state = OS_WL, symbol = "krnln_fnGetRunFileName", const_name = FN_GET_RUN_FILE_NAME,
    explain = "取当前被执行的易程序文件的名称"
)]
pub fn fn_get_run_file_name() -> &'static str { crate::runtime::core_app::executable_name() }

#[edk::edk_cmd(
    name = "读环境变量",
    eg = "GetEnv",
    category = 7,
    explain = "返回文本，它关连于一个操作系统环境变量。成功时返回所取得的值，失败则返回空文本",
    state = OS_WL,
    symbol = "krnln_fnGetEnv",
    const_name = FN_GET_ENV
)]
pub fn fn_get_env(
    #[arg(name = "环境变量名称")] arg1: &str,
) -> String {
    process_env::get_env(arg1)
}

#[edk::edk_cmd(
    name = "写环境变量",
    eg = "PutEnv",
    category = 7,
    explain = "修改或建立指定的操作系统环境变量。成功返回真，失败返回假",
    state = OS_WL,
    symbol = "krnln_fnPutEnv",
    const_name = FN_PUT_ENV
)]
pub fn fn_put_env(
    #[arg(name = "环境变量名称")] arg1: &str,
    #[arg(name = "欲写入内容")] arg2: &str,
) -> bool {
    process_env::put_env(arg1, arg2)
}

edk::edk_raw_cmd! {
    const_name: FN_RUN, entry_name: fn_run, name: "运行", eg: "run",
    explain: "本命令运行指定的可执行文件或者外部命令。如果成功，返回真，否则返回假",
    category: 15, state: OS_WL, ret: SDT_BOOL, symbol: "krnln_fnRun",
    args: [
        edk::edk_arg!("欲运行的命令行", SDT_TEXT),
        edk::edk_arg!("是否等待程序运行完毕", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("被运行程序窗口显示方式", SDT_INT, ArgState::OPTIONAL, "参数值可以为以下常量之一：1、#隐藏窗口； 2、#普通激活； 3、#最小化激活； 4、#最大化激活； 5、#普通不激活； 6、#最小化不激活。如果省略本参数，默认为“普通激活”方式"),
    ],
    body: |ret, args| {
    use crate::runtime::{file_io::sys, value};
        let cmd = value::arg_text(args, 0);
        let wait = value::arg_bool(args, 1, false);
        let show = value::arg_i32(args, 2, 2);
        value::write_bool(ret, sys::run_process(cmd, wait, show));
    },
}

#[edk::edk_cmd(
    name = "取启动时间", eg = "GetTickCount", category = 15, state = OS_WL, symbol = "krnln_fnGetTickCount", const_name = FN_GET_TICK_COUNT,
    explain = "返回自系统启动后到现在为止所经历过的毫秒数"
)]
pub fn fn_get_tick_count() -> i32 { crate::runtime::file_io::sys::get_tick_count() }

#[edk::edk_cmd(
    name = "延时", eg = "sleep", category = 15, state = OS_WL, symbol = "krnln_fnSleep", const_name = FN_SLEEP,
    explain = "本命令暂停当前程序的运行并等待指定的时间"
)]
pub fn fn_sleep(
    #[arg(name = "欲等待的时间", explain = "本参数指定欲暂停程序执行的时间，单位为毫秒")] arg1: i32,
) {
    if arg1 > 0 {
        std::thread::sleep(std::time::Duration::from_millis(arg1 as u64));
    }
}

#[edk::edk_cmd(
    name = "取硬盘特征字",
    eg = "GetHDiskCode",
    category = 18,
    state = OS_WL,
    explain = "返回电脑中第一个物理硬盘的物理特征字，该特征字是仅硬件相关的，也就是说与任何软件系统都无关（包括操作系统）。用户可以使用此特征字来限制自己的程序仅在某一台计算机上运行，以保护自己软件的版权。Linux 使用 sysfs 中首个硬盘的设备信息，结果不保证与 Windows 相同。命令执行后如果返回 0 ，表示此次取硬盘特征字失败。由于有可能是因为暂时的 I/O 冲突造成，因此失败后可以等待一段随机时间后再试（可以参看例程）。如果重复尝试四五次后仍然失败，表明该硬盘无法取出特征字",
    symbol = "krnln_fnGetHDiskCode",
    const_name = FN_GET_H_DISK_CODE
)]
pub fn fn_get_h_disk_code() -> i32 { dir_ops::get_h_disk_code() }

#[edk::edk_cmd(
    name = "取主机名", eg = "GetHostName", category = 20, state = OS_WL, symbol = "krnln_fnGetHostName", const_name = FN_GET_HOST_NAME,
    explain = "返回本机的主机名，用作在网络通讯中标志本机地址"
)]
pub fn fn_get_host_name() -> String { crate::runtime::file_io::net::get_host_name() }

#[edk::edk_cmd(
    name = "通信测试", eg = "ping", category = 20, state = OS_WL, symbol = "krnln_fnPing", const_name = FN_PING,
    explain = "测试与指定主机是否能够正常通讯。返回被测试主机的通讯响应时间。如果无法通讯或者测试失败，返回 -1。Linux 需要系统 ping 程序"
)]
pub fn fn_ping(
    #[arg(name = "被测试主机地址", explain = "可以为主机名、IP地址等")] arg1: &str,
    #[arg(name = "最长等待时间", explain = "指定最长等待被测试主机响应的时间，单位为毫秒。超过此时间即认为无法与被测试主机通讯。如果省略本参数，则默认为 10 * 1000 毫秒，即 10 秒")] arg2: Option<i32>,
) -> i32 {
    crate::runtime::file_io::net::ping(arg1, arg2.unwrap_or(10000))
}

#[edk::edk_cmd(
    name = "转换为主机名", eg = "IPToHostName", category = 20, state = OS_WL, symbol = "krnln_fnIPToHostName", const_name = FN_IP_TO_HOST_NAME,
    explain = "将指定的 IP 地址转换为其主机名。如果失败返回空文本"
)]
pub fn fn_ip_to_host_name(
    #[arg(name = "欲转换IP地址")] arg1: &str,
) -> String {
    crate::runtime::file_io::net::ip_to_host_name(arg1)
}

#[edk::edk_cmd(
    name = "转换为IP地址", eg = "HostNameToIP", category = 20, state = OS_WL, symbol = "krnln_fnHostNameToIP", const_name = FN_HOST_NAME_TO_IP,
    explain = "将指定的主机名转换为其 IP 地址。如果失败返回空文本"
)]
pub fn fn_host_name_to_ip(
    #[arg(name = "欲转换主机名")] arg1: &str,
) -> String {
    crate::runtime::file_io::net::host_name_to_ip(arg1)
}

#[edk::edk_cmd(
    name = "读配置项", eg = "GetKeyText", category = 15, state = OS_WL, symbol = "krnln_fnGetKeyText", const_name = FN_GET_KEY_TEXT,
    explain = "读取指定配置文件中指定项目的文本内容"
)]
pub fn fn_get_key_text(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲读入配置项所处节的名称")] arg2: &str,
    #[arg(name = "配置项名称", explain = "参数值指定欲读入配置项在其节中的名称")] arg3: &str,
    #[arg(name = "默认文本", explain = "如果指定配置项不存在，将返回此默认文本。如果指定配置项不存在且本参数被省略，将返回空文本")] arg4: Option<&str>,
) -> String {
    crate::runtime::file_io::ini::read_key(arg1, arg2, arg3, arg4.unwrap_or(""))
}

#[edk::edk_cmd(
    name = "写配置项", eg = "SetKeyText", category = 15, state = OS_WL, symbol = "krnln_fnSetKeyText", const_name = FN_SET_KEY_TEXT,
    explain = "将指定文本内容写入指定配置项中或者删除指定的配置项或节，如果指定配置文件不存在，将会自动创建。成功返回真，失败返回假"
)]
pub fn fn_set_key_text(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
    #[arg(name = "节名称", explain = "包含欲写入配置项所处节的名称")] arg2: &str,
    #[arg(name = "配置项名称", explain = "参数值指定欲写入配置项在其节中的名称。如果参数值被省略，则删除指定节及其下的所有配置项")] arg3: Option<&str>,
    #[arg(name = "欲写入值", explain = "参数值指定欲写入到指定配置项中的文本。如果参数值被省略，则删除所指定配置项")] arg4: Option<&str>,
) -> bool {
    crate::runtime::file_io::ini::write_key(arg1, arg2, arg3, arg4)
}

#[edk::edk_cmd(
    name = "取配置节名", eg = "GetSectionNames", category = 15, state = OS_WL, symbol = "krnln_fnGetSectionNames", const_name = FN_GET_SECTION_NAMES,
    explain = "返回指定配置文件中所有已有节名的文本数组"
)]
pub fn fn_get_section_names(
    #[arg(name = "配置文件名", explain = "指定配置文件的名称，通常以.ini作为文件名后缀")] arg1: &str,
) -> Vec<String> {
    crate::runtime::file_io::ini::list_sections(arg1)
}

#[edk::edk_cmd(
    name = "取操作系统类别", eg = "GetSysVer", category = 15, state = OS_WL, symbol = "krnln_fnGetSysVer", const_name = FN_GET_SYS_VER,
    explain = "返回当前操作系统的版本类别。返回值为以下值之一：0、未知； 1、Windows 32S； 2、Windows 9X (包含Win95、Win98、WinME等)； 3、Windows NT (包含WinNT、Win2000、WinXP等)； 4、Linux"
)]
pub fn fn_get_sys_ver() -> i32 { crate::runtime::file_io::sys::get_sys_ver() }

#[edk::edk_cmd(
    name = "取系统语言", eg = "GetSysLang", category = 15, state = OS_WL, symbol = "krnln_fnGetSysLang", const_name = FN_GET_SYS_LANG,
    explain = "返回当前系统运行时环境所支持的语言版本类型，为以下常量值之一： 1、GBK中文； 2、英文； 3、BIG5中文； 4、日文"
)]
pub fn fn_get_sys_lang() -> i32 { process_env::get_sys_lang() }

#[edk::edk_cmd(
    name = "DLL命令调用转向", eg = "SetDllCmdInf", category = 18, state = OS_WL, level = high, symbol = "krnln_fnSetDllCmdInf", const_name = FN_SET_DLL_CMD_INF,
    explain = "本命令用来设置下次程序中执行任意一条DLL命令时所使用的DLL库文件名和在DLL库文件中的调用命令名，此设置将覆盖该被调用DLL命令在程序设计时所提供的原始值。注意本命令仅对一次调用有效，即在程序执行一次任一DLL命令后，本命令的设置值将自动取消，不再对后续DLL命令调用起作用。可以通过本命令来实现对非固定DLL库文件中的DLL命令调用。命令执行成功返回真，如果指定DLL库文件不存在或该库文件中不存在所指定的调用命令名，则返回假"
)]
pub fn fn_set_dll_cmd_inf(
    #[arg(
        name = "DLL库文件名",
        explain = "指定欲调用DLL命令所处的DLL库全路径文件名，如果本参数为空文本或被省略，则取消上次调用本命令时所设置的信息，使其不再影响程序中对DLL命令的调用"
    )]
    arg1: Option<&str>,
    #[arg(
        name = "调用命令名",
        explain = "指定欲调用DLL命令在其所处DLL库文件中的名称。如果本参数为空文本或被省略，则当程序中下次调用DLL命令时将使用其程序设计时所提供的原始命令名。最好为本参数提供一个有效的调用命令名，这样做可以事先检查该调用命令名是否存在"
    )]
    arg2: Option<&str>,
) -> bool { process_env::set_dll_cmd_inf(arg1, arg2) }

edk::edk_raw_cmd! {
    const_name: FN_SET_ERROR_MANGER, entry_name: fn_set_error_manger, name: "置错误提示管理", eg: "SetErrorManger",
    explain: "本命令用来设置当运行时如果产生了导致程序崩溃的严重错误时用来对该错误进行详细提示的子程序地址，如果未进行此项设置，发生严重错误时运行时环境将自动提示该错误的详细信息并直接退出",
    category: 18, state: OS_WL, level: CommandLevel::HIGH, symbol: "krnln_fnSetErrorManger",
    args: [edk::edk_arg!("用作进行错误提示的子程序", SDT_SUB_PTR, ArgState::OPTIONAL, "注意该子程序必须接收两个参数，第一个参数为整数型，用作接收错误代码，第二个参数为文本型，用作接收详细错误文本。同时该子程序必须返回一个逻辑值，返回真表示已经自行处理完毕，系统将不再显示该错误信息，返回假表示由系统来继续显示该错误信息。以上设置必须完全正确，否则结果不能预测，另外，还请注意以下几点： 1、该错误提示子程序不要再引发新的错误； 2、在进入该错误提示子程序后，系统将自动关闭事件消息通知处理机制，也就是说任何事件将无法得到响应； 3、无论如何，当该子程序调用退出后，系统将自动将整个应用程序关闭。  如果省略本参数，系统将恢复错误提示的默认处理方式")],
    body: |ret, args| {
    use crate::runtime::{core_app, value};
        value::write_null(ret);
        let address = value::arg_at(args, 0)
            .filter(|slot| slot.dt_data_type == SDT_SUB_PTR)
            .map_or(0, |slot| unsafe { slot.value.sub_code_adr });
        core_app::set_error_handler(address);
    },
}

#[edk::edk_cmd(
    name = "置DLL装载目录", eg = "SetDllCmdLoadPath", category = 18, state = OS_WL, level = high, symbol = "krnln_fnSetDllCmdLoadPath", const_name = FN_SET_DLL_CMD_LOAD_PATH,
    explain = "本命令用来设置当程序中执行到DLL命令时装载其DLL库文件的优先装载路径，即系统将优先到该路径下去装载指定的DLL文件。本命令所设置结果对所有DLL命令设置中的未指定全路径的DLL库文件装载均有影响，且在程序运行期间全程有效。命令执行后返回系统在本次设置以前的值"
)]
pub fn fn_set_dll_cmd_load_path(
    #[arg(name = "DLL装载目录", explain = "本参数指定系统对DLL命令配置中DLL库文件的优先装载路径，如果被省略，则默认值为空文本")] arg1: Option<&str>,
) -> String {
    crate::runtime::core_app::set_dll_search_path(arg1.unwrap_or(""))
}

#[edk::edk_cmd(
    name = "取程序名称", eg = "GetAppName", category = 15, state = OS_WL, reserved = 49, symbol = "krnln_GetAppName", const_name = GET_APP_NAME,
    explain = "返回所指定类型的程序名称. 本命令为编译预处理命令."
)]
pub fn get_app_name(
    #[arg(name = "欲取的程序名称类型", explain = "1:当前语句所处子程序名称; 2:当前语句所处程序集名称; 3:当前语句所处易镜程序的全路径文件名称(注意如果编译时易镜程序没有保存,将为空); 4:当前语句所处程序配置信息中的程序名称;  5:当前语句所处程序配置信息中的作者名称; 6:当前语句所处易镜程序的无路径和后缀文件名称(注意如果编译时易镜程序没有保存,将为空)")] arg1: i32,
) -> String { process_env::get_app_name(arg1) }

#[edk::edk_cmd(
    name = "取操作系统类别2", eg = "GetSysVer2", category = 15, state = OS_WL, symbol = "krnln_fnGetSysVer2", const_name = FN_GET_SYS_VER2,
    explain = "返回当前操作系统的版本类别。返回值为以下值之一：0、未知； 1、Windows 32S； 2、Windows 9X (包含Win95、Win98、WinME等)； 3、其它Windows NT操作系统(不包括后面列出的)； 4、Linux； 5、Windows 10； 6、Windows Server 2016 Technical Preview； 7、Windows 8.1； 8、Windows Server 2012 R2； 9、Windows 8； 10、Windows Server 2012； 11、Windows 7； 12、Windows Server 2008 R2； 13、Windows Server 2008； 14、Windows Vista"
)]
pub fn fn_get_sys_ver2() -> i32 { crate::runtime::file_io::sys::get_sys_ver2() }

#[edk::edk_cmd(
    name = "取最后错误", eg = "GetLastError", category = 15, state = OS_WL, symbol = "krnln_fnGetLastError", const_name = FN_GET_LAST_ERROR,
    explain = "Windows 返回 GetLastError，Linux 返回当前线程的 errno。"
)]
pub fn fn_get_last_error() -> i32 { crate::runtime::file_io::sys::get_last_error() }

#[edk::edk_cmd(
    name = "取统一文本", eg = "GetUTextBin", category = 15, state = OS_WL, reserved = 54, symbol = "krnln_GetUTextBin", const_name = GET_U_TEXT_BIN,
    explain = "返回所指定文本的Unicode格式字节集"
)]
pub fn get_u_text_bin(
    #[arg(name = "待转换常量文本", explain = "提供将被转换到Unicode字节集的常量文本")] arg1: &str,
    #[arg(name = "转换到宽文本", explain = "本参数如果为真则转换到UTF-16宽字符文本,否则转换为UTF-8文本.本参数如果被省略,则默认值为真.")] arg2: Option<bool>,
    #[arg(name = "添加结束零字符", explain = "本参数如果为真则在文本尾部添加结束零字符,为假则不添加.本参数如果被省略,则默认值为真.")] arg3: Option<bool>,
) -> edk::Bytes { process_env::get_u_text_bin(arg1, arg2, arg3) }

#[edk::edk_cmd(
    name = "取统一文本长度", eg = "GetUTextLength", category = 15, state = OS_WL, reserved = 55, symbol = "krnln_GetUTextLength", const_name = GET_U_TEXT_LENGTH,
    explain = "返回所指定文本转换到Unicode格式文本后的字符数目"
)]
pub fn get_u_text_length(
    #[arg(name = "待转换常量文本", explain = "提供将被转换到Unicode字节集的常量文本")] arg1: &str,
    #[arg(name = "转换到宽文本", explain = "本参数如果为真则转换到UTF-16宽字符文本,否则转换为UTF-8文本.本参数如果被省略,则默认值为真.")] arg2: Option<bool>,
) -> i32 { process_env::get_u_text_length(arg1, arg2) }

#[edk::edk_cmd(
    name = "运行控制台程序",
    eg = "RunConsoleApp",
    category = 18,
    state = OS_WL,
    explain = "运行指定的控制台程序(不会打开控制台窗口),返回是否运行成功。Linux 直接执行程序并解析参数中的引号，使用管道时需显式调用 shell。",
    symbol = "krnln_fnRunConsoleApp",
    const_name = FN_RUN_CONSOLE_APP
)]
pub fn fn_run_console_app(
    #[arg(name = "欲运行的命令行", explain = "提供欲运行控制台程序的命令行文本")] arg1: &str,
    #[arg(name = "标准输出内容存放变量", explain = "控制台程序在运行期间输出到标准输出设备的所有内容将被存放到此变量中。如果参数被省略，默认值为无")] arg2: Option<edk::ByRef<'_, String>>,
    #[arg(name = "错误输出内容存放变量", explain = "控制台程序在运行期间输出到标准错误设备的所有内容将被存放到此变量中。如果参数被省略，默认值为无")] arg3: Option<edk::ByRef<'_, String>>,
    #[arg(name = "返回值存放变量", explain = "控制台程序退出时所提供的返回值将被存放到此变量中。如果参数被省略，默认值为无")] arg4: Option<edk::ByRef<'_, i32>>,
) -> bool { process_env::run_console_app(arg1, arg2, arg3, arg4) }

#[edk::edk_cmd(
    name = "取核心库版本", eg = "GetKrnlLibVer", category = 18, state = OS_WL, symbol = "krnln_fnGetKrnlLibVer", const_name = FN_GET_KRNL_LIB_VER,
    explain = "返回核心库的当前版本号"
)]
pub fn fn_get_krnl_lib_ver() -> f64 {
    if cfg!(feature = "ert") { 1.0 } else { 5.7 }
}

#[edk::edk_cmd(
    name = "延迟", eg = "Delay", category = 15, state = OS_WL, symbol = "krnln_fnDelay", const_name = FN_DELAY,
    explain = "延迟一段时间，然后继续执行后面的程序代码。与“延时()”命令不同的是，本命令在等待期间允许处理系统及界面事件。"
)]
pub fn fn_delay(
    #[arg(name = "等待时间", explain = "单位为毫秒。提示：1000毫秒等于1秒。")] arg1: i32,
) { process_env::delay_ms(arg1); }
