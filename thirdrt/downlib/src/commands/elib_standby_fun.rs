//! 命令 3「备用命令2-1」 (GDownLibStandbyFun)

#[edk::edk_cmd(
    name = "备用命令2-1",
    eg = "GDownLibStandbyFun",
    explain = "备用命令",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_elib_Standby_Fun",
    const_name = CMD
)]
pub fn implement() -> bool {
    false
}
