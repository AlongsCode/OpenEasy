//! 命令 11「到指定行」 (row_seek)

#[edk::edk_cmd(
    name = "到指定行",
    eg = "row_seek",
    explain = "将当前记录指针移动到指定行，移动成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_row_seek",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "记录位置", explain = "本参数是准备移动到的新记录号，记录号值从 0 开始")] arg2: i64,
) -> bool {
    crate::runtime::row_seek(arg1, arg2)
}
