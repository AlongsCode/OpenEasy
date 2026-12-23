//! 命令 24「取客户端版本」 (client_info)

#[edk::edk_cmd(
    name = "取客户端版本",
    eg = "client_info",
    explain = "取得MYSQL客户端的版本信息并设置结果变量，成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_get_client_info",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "结果变量", explain = "本参数存放调用本命令后的结果")] arg1: edk::ByRef<'_, String>,
) -> bool {
    arg1.set(crate::runtime::get_client_info().to_string());
    true
}
