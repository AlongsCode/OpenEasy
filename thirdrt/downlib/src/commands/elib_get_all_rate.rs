//! 命令 2「取总下载速度」 (GetAllRate)

#[edk::edk_cmd(
    name = "取总下载速度",
    eg = "GetAllRate",
    explain = "获得所有任务的下载速度",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "downlib_elib_Get_All_Rate",
    const_name = CMD
)]
pub fn implement() -> i32 {
    crate::runtime::total_rate()
}
