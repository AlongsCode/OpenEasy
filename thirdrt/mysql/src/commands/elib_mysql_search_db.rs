//! 命令 27「查找库」 (search_db)

#[edk::edk_cmd(
    name = "查找库",
    eg = "search_db",
    explain = "查找一个数据库。找到返回真，没找到返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_search_db",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "库名", explain = "本参数是将要查找的库的名称")] arg2: &str,
) -> bool {
    crate::runtime::search_db(arg1, arg2)
}
