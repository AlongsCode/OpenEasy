//! 命令 5「释放记录集」 (free_result)

#[edk::edk_cmd(
    name = "释放记录集",
    eg = "free_result",
    explain = "释放记录集之后，原记录集句柄不可再用。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_free_result",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) {
    crate::runtime::free_result(arg1);
}
