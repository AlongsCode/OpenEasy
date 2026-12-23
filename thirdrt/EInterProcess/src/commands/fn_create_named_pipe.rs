//! 命令 0「创建命名管道」 (CreateNamedPipe)

#[edk::edk_cmd(
    name = "创建命名管道",
    eg = "CreateNamedPipe",
    explain = "命名管道可在不同进程之间，支持可靠的、单向或双向的数据通信。创建成功返回命名管道的句柄，否则返回0",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnCreateNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "名称", explain = "欲创建命名管道的名称")] arg1: &str
) -> i32 {
    crate::bridge::create_pipe(arg1)
}
