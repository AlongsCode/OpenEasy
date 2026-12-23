//! 命令 6「关闭命名管道」 (ReleaseNamedPipe)

#[edk::edk_cmd(
    name = "关闭命名管道",
    eg = "ReleaseNamedPipe",
    explain = "关闭并释放已经创建的命名管道。请在监听操作结束后关闭管道",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnReleaseNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道句柄", explain = "已经创建的命名管道句柄")] arg1: i32
) {
    crate::bridge::close_pipe(arg1)
}
