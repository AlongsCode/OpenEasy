//! 命令 4「取记录集」 (store_result)

#[edk::edk_cmd(
    name = "取记录集",
    eg = "store_result",
    explain = "得到查询后的记录的集合(简称：记录集)。返回记录集句柄。当使用完记录集后要通过“释放记录集”命令来释放记录集",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_store_result",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> edk::UIntPtr {
    crate::runtime::store_result(arg1)
}
