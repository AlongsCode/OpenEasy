//! 命令 16「备用命令15」 (GDownLibStandbyFun)

#[edk::edk_cmd(
    name = "备用命令15",
    eg = "GDownLibStandbyFun",
    explain = "备用命令",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_GDownLibStandbyFun_13",
    const_name = CMD
)]
pub fn implement() -> bool {
    false
}
