//! 命令 14「取字段总数」 (num_fields)

#[edk::edk_cmd(
    name = "取字段总数",
    eg = "num_fields",
    explain = "取得记录集的字段总数，返回字段总数",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_num_fields",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) -> i32 {
    crate::runtime::num_fields(arg1)
}
