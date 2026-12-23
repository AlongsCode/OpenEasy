//! 命令 28「取库名列表」 (show_databases)

#[edk::edk_cmd(
    name = "取库名列表",
    eg = "show_databases",
    explain = "取得数据库名称的列表。成功返回真，失败返回假。结果可以通过“取记录集”取得",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_show_databases",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> bool {
    crate::runtime::show_databases(arg1)
}
