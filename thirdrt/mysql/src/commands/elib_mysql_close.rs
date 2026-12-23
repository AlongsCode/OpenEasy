//! 命令 2「断开MySql」 (mysql_close)

#[edk::edk_cmd(
    name = "断开MySql",
    eg = "mysql_close",
    explain = "断开一个MySql连接。断开之后原连接句柄不可再用。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_close",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值。对于参数值为0的情况不执行任何操作（注意，本库3.0以前的版本在参数为0时执行断开最后一次连接，易语言5.0针对静态编译对此库进行改造后已不支持该功能）。")] arg1: edk::UIntPtr,
) {
    crate::runtime::close(arg1);
}
