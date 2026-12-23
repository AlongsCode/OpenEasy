//! 命令 38「修改用户」 (change_user)

#[edk::edk_cmd(
    name = "修改用户",
    eg = "change_user",
    explain = "修改一个用户。成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_change_user",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "用户名", explain = "本参数是将要修改的用户名")] arg2: &str,
    #[arg(name = "主机名", explain = "本参数是与新用户相关联的主机名")] arg3: &str,
    #[arg(name = "库名", explain = "本参数是用户操作的新库，如果为空文本或“*”，则为所有库")] arg4: &str,
    #[arg(name = "表名", explain = "本参数是用户操作的新表，当库名不为空文本或“*”时本参数可以为空文本或“*”即所有表，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg5: &str,
    #[arg(name = "权限", explain = "本参数是用户的新权限。如果为零则无任何权限")] arg6: i32,
) -> bool {
    crate::runtime::change_user(arg1, arg2, arg3, arg4, arg5, arg6)
}
