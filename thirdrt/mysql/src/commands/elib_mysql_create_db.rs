//! 命令 25「创建库」 (create_db)

#[edk::edk_cmd(
    name = "创建库",
    eg = "create_db",
    explain = "创建一个数据库。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_create_db",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "库名", explain = "本参数是将用创建的库的名称，如果为中文库名请在字段名两边加“`”，如：`测试库`")] arg2: &str,
) -> bool {
    crate::runtime::create_db(arg1, arg2)
}
