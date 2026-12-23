//! 命令 16「字段名到序号」 (field_index)

#[edk::edk_cmd(
    name = "字段名到序号",
    eg = "field_index",
    explain = "通过字段名得到序号，如果成功返回真，结果变量为得到的序号，失败返回假，结果变量无效",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_field_index",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "字段名", explain = "本参数是字段的名称")] arg2: &str,
    #[arg(name = "结果变量", explain = "本参数是存放返回的序号的变量")] arg3: edk::ByRef<'_, i32>,
) -> bool {
    if let Some(idx) = crate::runtime::field_index(arg1, arg2) {
        arg3.set(idx);
        true
    } else {
        false
    }
}
