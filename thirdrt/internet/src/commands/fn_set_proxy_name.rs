//! 命令 6「置代理服务器」 (SetProxyName)

#[edk::edk_cmd(
    name = "置代理服务器",
    eg = "SetProxyName",
    category = 2,
    explain = "设置本库此后的HTTP和FTP新建连接所使用的代理服务器信息。对FTP操作而言，目前不支持代理服务器验证，将忽略用户名和密码参数。",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnSetProxyName",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "代理服务器名称", explain = "如果要取消代理服务器设置，请提供空文本。如果本参数被省略，默认值为空文本")] arg1: Option<&str>,
    #[arg(name = "用户名")] arg2: Option<&str>,
    #[arg(name = "密码")] arg3: Option<&str>,
) {
    crate::legacy::set_proxy_name(arg1, arg2, arg3);
}
