//! 命令 5「断开管道连接」 (DisConnectNamedPipe)

#[edk::edk_cmd(
    name = "断开管道连接",
    eg = "DisConnectNamedPipe",
    explain = "一个命名管道的客户断开与命名管道的连接",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnDisConnectNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道句柄", explain = "已经连接的命名管道句柄")] arg1: i32
) {
    crate::bridge::disconnect(arg1)
}
