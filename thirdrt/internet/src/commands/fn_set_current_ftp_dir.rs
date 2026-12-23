//! 命令 16「FTP置现行目录」 (SetCurrentFtpDir)

#[edk::edk_cmd(
    name = "FTP置现行目录",
    eg = "SetCurrentFtpDir",
    category = 2,
    explain = "设置FTP服务器上的当前目录，设置后可以在其他FTP命令中使用相对路径来指定文件。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnSetCurrentFtpDir",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "FTP目录路径")] arg1: &str,
) -> bool {
    crate::legacy::set_current_ftp_dir(arg1)
}
