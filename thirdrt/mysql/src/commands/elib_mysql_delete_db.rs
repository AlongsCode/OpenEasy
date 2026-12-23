//! 命令 26「删除库」 (delete_db)

#[edk::edk_cmd(
    name = "删除库",
    eg = "delete_db",
    explain = "删除一个数据库。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_delete_db",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "库名", explain = "本参数是将要删除的库的名称")] arg2: &str,
) -> bool {
    crate::runtime::delete_db(arg1, arg2)
}
