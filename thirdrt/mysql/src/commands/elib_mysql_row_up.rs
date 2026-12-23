//! 命令 9「到上一行」 (row_up)

#[edk::edk_cmd(
    name = "到上一行",
    eg = "row_up",
    explain = "将当前记录指针向上移动一行，返回移动后的位置",
    os = edk::abi::OsFlag::NONE,
    state = edk::abi::CommandState::HIDDEN,
    symbol = "mysql_elib_mysql_row_up",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) -> i64 {
    crate::runtime::row_up(arg1)
}
