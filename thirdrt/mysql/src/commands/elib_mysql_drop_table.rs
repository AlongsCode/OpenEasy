//! 命令 31「删除表」 (drop_table)

#[edk::edk_cmd(
    name = "删除表",
    eg = "drop_table",
    explain = "删除一个表。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_drop_table",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是将要删除的表的表名，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
) -> bool {
    crate::runtime::drop_table(arg1, arg2)
}
