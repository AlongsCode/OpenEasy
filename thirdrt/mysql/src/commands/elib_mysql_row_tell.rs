//! 命令 8「当前行号」 (row_tell)

#[edk::edk_cmd(
    name = "当前行号",
    eg = "row_tell",
    explain = "获得记录集指针指向的行的位置",
    os = edk::abi::OsFlag::NONE,
    state = edk::abi::CommandState::HIDDEN,
    symbol = "mysql_elib_mysql_row_tell",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
) -> i64 {
    crate::runtime::row_tell(arg1)
}
