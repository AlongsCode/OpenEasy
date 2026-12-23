//! 命令 21「取字段宽度」 (field_len)

#[edk::edk_cmd(
    name = "取字段宽度",
    eg = "field_len",
    explain = "取得指定字段的名称宽度，出错返回-1",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_fetch_field_len",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "字段序号", explain = "本参数是您要取的宽度的字段的序号")] arg2: i32,
) -> i32 {
    crate::runtime::fetch_field_len(arg1, arg2)
}
