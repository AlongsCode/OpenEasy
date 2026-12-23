//! 命令 15「FTP删除目录」 (RemoveFtpDir)

#[edk::edk_cmd(
    name = "FTP删除目录",
    eg = "RemoveFtpDir",
    category = 2,
    explain = "删除FTP服务器上的指定目录。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnRemoveFtpDir",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "FTP目录路径")] arg1: &str,
) -> bool {
    crate::legacy::remove_ftp_dir(arg1)
}
