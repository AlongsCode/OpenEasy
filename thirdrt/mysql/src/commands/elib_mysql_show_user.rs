//! 命令 37「取用户列表」 (show_user)

#[edk::edk_cmd(
    name = "取用户列表",
    eg = "show_user",
    explain = "取得用户名列表。成功返回真，失败返回假。结果可以通过“取记录集”取得。注：记录集字段0为主机名，1是用户名，2是密码等，详情请参考mysql.user表",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_show_user",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> bool {
    crate::runtime::show_user(arg1)
}
