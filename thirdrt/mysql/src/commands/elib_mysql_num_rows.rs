//! 命令 7「取记录集行数」 (num_rows)

#[edk::edk_cmd(
    name = "取记录集行数",
    eg = "num_rows",
    explain = "获取记录集的行数",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_num_rows",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) -> i64 {
    crate::runtime::num_rows(arg1)
}
