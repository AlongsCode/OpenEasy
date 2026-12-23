//! 命令 15「序号到字段名」 (field_name)

#[edk::edk_cmd(
    name = "序号到字段名",
    eg = "field_name",
    explain = "通过序号得到字段名，如果成功返回真，结果变量为得到的字段名，失败返回假，结果变量无效",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_field_name",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "记录集句柄", explain = "本参数必须是本进程调用“取记录集”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "序号", explain = "本参数是字段的序号")] arg2: i32,
    #[arg(name = "结果变量", explain = "本参数是存放返回的字段名的变量")] arg3: edk::ByRef<'_, String>,
) -> bool {
    if let Some(name) = crate::runtime::field_name(arg1, arg2) {
        arg3.set(name);
        true
    } else {
        false
    }
}
