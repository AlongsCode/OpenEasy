//! 命令 1「断开发信服务器」 (DisconnectSmtpServer)

#[edk::edk_cmd(
    name = "断开发信服务器",
    eg = "DisconnectSmtpServer",
    explain = "断开通过“连接发信服务器”命令建立的到SMTP邮件发送服务器的连接",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnDisconnectSmtpServer",
    const_name = CMD
)]
pub fn implement() {
    crate::legacy::disconnect_smtp_server();
}
