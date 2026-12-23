//! 命令 1「监听命名管道」 (ListenNamedPipe)

#[edk::edk_cmd(
    name = "监听命名管道",
    eg = "ListenNamedPipe",
    explain = "监听一个已经创建好的命名管道，等待客户的连接，如果有客户连接则返回，没有客户连接的情况下，该方法处于“锁定”模式，不再向下执行。如果监听失败返回假",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnListenNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道句柄", explain = "已经创建的命名管道句柄")] arg1: i32,
) -> bool {
    crate::bridge::listen(arg1)
}
