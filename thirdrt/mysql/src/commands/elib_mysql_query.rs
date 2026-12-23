//! 命令 3「执行SQL语句」 (mysql_query)

#[edk::edk_cmd(
    name = "执行SQL语句",
    eg = "mysql_query",
    explain = "执行一条SQL语句，执行成功返回真，失败返回假。如果执行成功可以通过“取记录集”命令得到记录集句柄。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    level = high,
    symbol = "mysql_elib_mysql_query",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "Sql语句", explain = "本参数是设置查询数据库的SQL语句，如Select,Update,Insert,Delete等等语句。详细信息请参考相关SQL语言书籍")] arg2: &str,
) -> bool {
    crate::runtime::query(arg1, arg2)
}
