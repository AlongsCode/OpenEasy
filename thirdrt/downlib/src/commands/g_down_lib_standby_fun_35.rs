//! 命令 35「备用命令24」 (GDownLibStandbyFun)

#[edk::edk_cmd(
    name = "备用命令24",
    eg = "GDownLibStandbyFun",
    explain = "备用命令",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_GDownLibStandbyFun_17",
    const_name = CMD
)]
pub fn implement() -> bool {
    false
}
