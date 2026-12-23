//! 命令 40「删除索引」 (drop_index)

#[edk::edk_cmd(
    name = "删除索引",
    eg = "drop_index",
    explain = "删除一个索引。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_drop_index",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是将要删除的索引所在的表，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "索引名", explain = "本参数是将要删除的索引")] arg3: &str,
) -> bool {
    crate::runtime::drop_index(arg1, arg2, arg3)
}
