//! 命令 0「连接发信服务器」 (ConnectSmtpServer)

#[edk::edk_cmd(
    name = "连接发信服务器",
    eg = "ConnectSmtpServer",
    explain = "连接到指定的SMTP邮件发送服务器，成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnConnectSmtpServer",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "发信邮件服务器地址", explain = "指定用作发送邮件的SMTP邮件服务器地址")] arg1: &str,
    #[arg(name = "端口号", explain = "指定欲连接到SMTP邮件服务器上的端口号，如果本参数被省略，默认值为标准 25 端口")] arg2: Option<i32>,
    #[arg(name = "用户名", explain = "指定在SMTP邮件服务器上的用户帐号名称，如果本参数被省略，默认值为空文本，即无需登录")] arg3: Option<&str>,
    #[arg(name = "密码", explain = "指定在SMTP邮件服务器上的用户帐号密码，如果本参数被省略，默认值为空文本，即无需登录")] arg4: Option<&str>,
    #[arg(name = "最长等待时间", explain = "指定在发信过程中等待SMTP邮件服务器响应的最大时间，单位为毫秒，如果本参数被省略，默认值为 2000 毫秒")] arg5: Option<i32>,
) -> bool {
    crate::legacy::connect_smtp_server(arg1, arg2, arg3, arg4, arg5)
}
