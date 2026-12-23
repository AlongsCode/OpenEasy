//! 命令 2「连接命名管道」 (ConnectNamedPipe)

#[edk::edk_cmd(
    name = "连接命名管道",
    eg = "ConnectNamedPipe",
    explain = "连接一个已经创建完毕并在监听的命名管道。连接成功返回管道的句柄，失败返回0",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnConnectNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道名称", explain = "欲连接命名管道的名称")] arg1: &str,
    #[arg(
        name = "超时时间",
        explain = "连接命名管道时的等待时间，-1为无限等待，其他为具体的等待时间，单位是毫秒"
    )]
    arg2: i32,
) -> i32 {
    crate::bridge::connect(arg1, arg2)
}
