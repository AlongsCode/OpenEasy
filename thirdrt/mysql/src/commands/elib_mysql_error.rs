//! 命令 41「取错误文本」 (error_info)

#[edk::edk_cmd(
    name = "取错误文本",
    eg = "error_info",
    explain = "有错误发生返回真，并填充错误信息，没错误发生返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_error",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "错误信息", explain = "本参数为错误信息字符串")] arg2: edk::ByRef<'_, String>,
) -> bool {
    if let Some(err) = crate::runtime::get_error(arg1) {
        arg2.set(err);
        true
    } else {
        false
    }
}
