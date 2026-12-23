//! 命令 3「读命名管道」 (ReadNamedPipe)

#[edk::edk_cmd(
    name = "读命名管道",
    eg = "ReadNamedPipe",
    explain = "从命名管道中读取数据。成功返回真，失败返回假",
    category = 1,
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "einterprocess_fnReadNamedPipe",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "命名管道句柄", explain = "欲读取的命名管道句柄")] arg1: i32,
    #[arg(name = "数据", explain = "从命名管道中读取出的数据")] arg2: edk::ByRef<'_, edk::Bytes>,
) -> bool {
    crate::bridge::read_pipe(arg1, arg2)
}
