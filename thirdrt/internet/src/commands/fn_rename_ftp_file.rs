//! 命令 13「FTP文件改名」 (RenameFtpFile)

#[edk::edk_cmd(
    name = "FTP文件改名",
    eg = "RenameFtpFile",
    category = 2,
    explain = "更改FTP服务器上指定文件的名称。成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnRenameFtpFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲改名的FTP文件", explain = "本参数指定FTP服务器上欲改名文件的路径")] arg1: &str,
    #[arg(name = "新文件名称", explain = "本参数指定欲改为的文件名称")] arg2: &str,
) -> bool {
    crate::legacy::rename_ftp_file(arg1, arg2)
}
