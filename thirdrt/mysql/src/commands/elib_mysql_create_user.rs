//! 命令 34「创建用户」 (create_user)

#[edk::edk_cmd(
    name = "创建用户",
    eg = "create_user",
    explain = "创建一个用户。成功返回真，失败返回假。具体规则请参见MYSQL相关手册",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_create_user",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "主机", explain = "本参数是与新用户相关联的主机名，如果为空文本则为所有主机")] arg2: &str,
    #[arg(name = "用户名", explain = "本参数是新用户名")] arg3: &str,
    #[arg(name = "密码", explain = "本参数是用户的密码")] arg4: &str,
    #[arg(name = "库名", explain = "本参数是新用户所操作的库，如果为空文本或“*”，则为所有库，如果为中文表名请在表名两边加“`”")] arg5: &str,
    #[arg(name = "表名", explain = "本参数是新用户所操作的表，当库名不为空文本或“*”时本参数可以为空文本或“*”即所有表，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg6: &str,
    #[arg(name = "权限", explain = "本参数是新用户对库或表的操作权限。如果为零则为无权限")] arg7: i32,
) -> bool {
    crate::runtime::create_user(arg1, arg2, arg3, arg4, arg5, arg6, arg7)
}
