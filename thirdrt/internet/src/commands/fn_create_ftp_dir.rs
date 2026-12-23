//! 命令 14「FTP创建目录」 (CreateFtpDir)

#[edk::edk_cmd(
    name = "FTP创建目录",
    eg = "CreateFtpDir",
    category = 2,
    explain = "在FTP服务器上指定位置处创建新的目录。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnCreateFtpDir",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "FTP目录路径")] arg1: &str,
) -> bool {
    crate::legacy::create_ftp_dir(arg1)
}
