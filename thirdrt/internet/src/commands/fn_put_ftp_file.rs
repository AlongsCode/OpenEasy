//! 命令 11「FTP文件上传」 (PutFtpFile)

#[edk::edk_cmd(
    name = "FTP文件上传",
    eg = "PutFtpFile",
    category = 2,
    explain = "将本地文件上传到FTP服务器上的指定位置，成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnPutFtpFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲上传的本地文件", explain = "本参数指定欲上传到FTP服务器上本地文件的路径")] arg1: &str,
    #[arg(name = "FTP文件路径", explain = "本参数指定上传到FTP服务器上文件的保存位置")] arg2: &str,
    #[arg(name = "是否使用ASCII码方式", explain = "指定是否使用ASCII编码方式传递文件数据。如果本参数被省略，默认值为假，即使用二进制方式传送")] arg3: Option<bool>,
) -> bool {
    crate::legacy::put_ftp_file(arg1, arg2, arg3)
}
