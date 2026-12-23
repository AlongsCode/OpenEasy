//! 命令 23「取服务器版本」 (server_info)

#[edk::edk_cmd(
    name = "取服务器版本",
    eg = "server_info",
    explain = "取得MYSQL服务器的版本信息并设置结果变量，成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_get_server_info",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "结果变量", explain = "本参数存放调用本命令后的结果")] arg2: edk::ByRef<'_, String>,
) -> bool {
    if let Some(ver) = crate::runtime::get_server_info(arg1) {
        arg2.set(ver);
        true
    } else {
        false
    }
}
