//! 命令 50「返回服务器状态」 (mysql_status)

#[edk::edk_cmd(
    name = "返回服务器状态",
    eg = "mysql_status",
    explain = "返回一个服务器状态字符串",
    os = edk::abi::OsFlag::NONE,
    state = edk::abi::CommandState::HIDDEN,
    symbol = "mysql_elib_mysql_status",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "状态信息", explain = "本参数为状态信息字符串")] arg2: edk::ByRef<'_, String>,
) -> bool {
    if let Some(st) = crate::runtime::status(arg1) {
        arg2.set(st);
        true
    } else {
        false
    }
}
