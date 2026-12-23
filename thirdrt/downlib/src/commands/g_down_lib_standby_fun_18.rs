//! 命令 18「备用命令17」 (GDownLibStandbyFun)

#[edk::edk_cmd(
    name = "备用命令17",
    eg = "GDownLibStandbyFun",
    explain = "备用命令",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_GDownLibStandbyFun_15",
    const_name = CMD
)]
pub fn implement() -> bool {
    false
}
