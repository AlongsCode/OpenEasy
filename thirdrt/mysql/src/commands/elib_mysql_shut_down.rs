//! 命令 49「关闭MySql」 (shupdown_mysql)

#[edk::edk_cmd(
    name = "关闭MySql",
    eg = "shupdown_mysql",
    explain = "让数据库服务器关闭。连接的用户必须有shutdown权限，成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_ShutDown",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> bool {
    crate::runtime::shutdown(arg1)
}
