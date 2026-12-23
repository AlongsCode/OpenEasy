//! 命令 17「FTP取现行目录」 (GetCurrentFtpDir)

#[edk::edk_cmd(
    name = "FTP取现行目录",
    eg = "GetCurrentFtpDir",
    category = 2,
    explain = "返回FTP服务器上的当前目录。成功返回目录路径，失败返回空文本",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetCurrentFtpDir",
    const_name = CMD
)]
pub fn implement() -> String {
    crate::legacy::get_current_ftp_dir()
}
