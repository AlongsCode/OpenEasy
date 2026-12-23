//! 命令 13「到尾行」 (row_cauda)

#[edk::edk_cmd(
    name = "到尾行",
    eg = "row_cauda",
    explain = "将当前记录指针移动到记录集尾记录，移动成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_row_cauda",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) -> bool {
    crate::runtime::row_cauda(arg1)
}
