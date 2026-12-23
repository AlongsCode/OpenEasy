//! 命令 11「断开收信服务器」 (DisConnectPop3Server)

#[edk::edk_cmd(
    name = "断开收信服务器",
    eg = "DisConnectPop3Server",
    explain = "断开通过“连接收信服务器”命令建立的到POP3邮件接收服务器的连接。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "pop3_fnDisConnectServer",
    const_name = CMD
)]
pub fn implement() {
    crate::client::quit();
}
