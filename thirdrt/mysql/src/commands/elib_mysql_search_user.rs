//! 命令 36「查找用户」 (search_user)

#[edk::edk_cmd(
    name = "查找用户",
    eg = "search_user",
    explain = "查找一个用户。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_search_user",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "用户名", explain = "本参数是欲查找的用户名")] arg2: &str,
    #[arg(name = "主机", explain = "本参数是与用户名相关联的主机名，实际对应mysql.user表中的host字段")] arg3: &str,
) -> bool {
    crate::runtime::search_user(arg1, arg2, arg3)
}
