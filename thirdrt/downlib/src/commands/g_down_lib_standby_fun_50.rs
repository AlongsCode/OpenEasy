//! 命令 50「备用命令31」 (GDownLibStandbyFun)

#[edk::edk_cmd(
    name = "备用命令31",
    eg = "GDownLibStandbyFun",
    explain = "备用命令",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_GDownLibStandbyFun_23",
    const_name = CMD
)]
pub fn implement() -> bool {
    false
}
