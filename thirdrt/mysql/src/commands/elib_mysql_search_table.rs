//! 命令 32「查找表」 (search_table)

#[edk::edk_cmd(
    name = "查找表",
    eg = "search_table",
    explain = "查找一个表，找到返回真，没找到返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_search_table",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是将要查找的表的表名，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
) -> bool {
    crate::runtime::search_table(arg1, arg2)
}
