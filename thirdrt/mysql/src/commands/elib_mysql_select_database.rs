//! 命令 48「选择库」 (select_database)

#[edk::edk_cmd(
    name = "选择库",
    eg = "select_database",
    explain = "选择一个数据库为当前用户默认使用的数据库，成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_select_database",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "库名", explain = "本参数为要选择的数据库名")] arg2: &str,
) -> bool {
    crate::runtime::select_database(arg1, arg2)
}
