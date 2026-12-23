//! 命令 44「回滚事务」 (rollback_trans)

#[edk::edk_cmd(
    name = "回滚事务",
    eg = "rollback_trans",
    explain = "回滚一件事务。成功返回真，失败返回假。注意 事务不可以用于MyISAM数据表类型，但是返回值为真。关于数据表类型设置请参考相关MYSQL资料",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_rollback",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> bool {
    crate::runtime::rollback(arg1)
}
