//! 命令 9「断开FTP服务器」 (DisconnectFTPServer)

#[edk::edk_cmd(
    name = "断开FTP服务器",
    eg = "DisconnectFTPServer",
    category = 2,
    explain = "断开通过“连接FTP服务器”命令建立的到互联网上FTP服务器的连接，本命令执行后不能再进行FTP操作",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnDisconnectFTPServer",
    const_name = CMD
)]
pub fn implement() {
    crate::legacy::disconnect_ftp_server();
}
