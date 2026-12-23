//! 命令 12「FTP删除文件」 (DeleteFtpFile)

#[edk::edk_cmd(
    name = "FTP删除文件",
    eg = "DeleteFtpFile",
    category = 2,
    explain = "删除FTP服务器上的指定文件。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnDeleteFtpFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲删除的FTP文件", explain = "本参数指定在FTP服务器上欲删除文件的路径")] arg1: &str,
) -> bool {
    crate::legacy::delete_ftp_file(arg1)
}
