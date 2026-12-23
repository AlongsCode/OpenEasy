//! 命令 4「写命名管道」 (WriteNamedPipe)

#[edk::edk_cmd(
    name = "写命名管道",
    eg = "WriteNamedPipe",
    explain = "向命名管道中写入数据，返回实际写入到命名管道中的字节数",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnWriteNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道句柄", explain = "欲写入的命名管道句柄")] arg1: i32,
    #[arg(name = "数据", explain = "欲向命名管道中写入的数据")] arg2: &[u8],
) -> i32 {
    crate::bridge::write_pipe(arg1, arg2)
}
