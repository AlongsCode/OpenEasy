//! 命令 8「连接FTP服务器」 (ConnectFTPServer)

#[edk::edk_cmd(
    name = "连接FTP服务器",
    eg = "ConnectFTPServer",
    category = 2,
    explain = "连接到互联网上指定地址处的FTP服务器。在进行所有FTP操作之前必须首先成功连接FTP服务器。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnConnectFTPServer",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "FTP服务器地址", explain = "本参数指定FTP服务器在互联网上的地址")] arg1: &str,
    #[arg(name = "用户名", explain = "本参数提供用作通过FTP服务器用户验证的用户名称，如果被省略，默认值为匿名用户名“anonymous”")] arg2: Option<&str>,
    #[arg(name = "密码", explain = "本参数提供用作通过FTP服务器用户验证的密码，如果被省略，默认值为空文本")] arg3: Option<&str>,
    #[arg(name = "端口号", explain = "本参数提供欲连接到FTP服务器上的端口号，如果被省略，默认值为标准端口 21 ")] arg4: Option<i32>,
    #[arg(name = "是否使用被动语义", explain = "如果本参数被省略，默认值为假")] arg5: Option<bool>,
) -> bool {
    crate::legacy::connect_ftp_server(arg1, arg2, arg3, arg4, arg5)
}
