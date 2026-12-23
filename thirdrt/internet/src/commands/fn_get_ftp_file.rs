//! 命令 10「FTP文件下载」 (GetFtpFile)

#[edk::edk_cmd(
    name = "FTP文件下载",
    eg = "GetFtpFile",
    category = 2,
    explain = "将FTP服务器上的指定文件下载到本地，成功返回真，失败返回假",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetFtpFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "欲下载的FTP文件", explain = "本参数指定在FTP服务器上欲下载文件的路径")] arg1: &str,
    #[arg(name = "本地文件名", explain = "本参数指定被下载文件的本地保存位置")] arg2: &str,
    #[arg(name = "是否使用ASCII码方式", explain = "指定是否使用ASCII编码方式传递文件数据。如果本参数被省略，默认值为假，即使用二进制方式传送")] arg3: Option<bool>,
) -> bool {
    crate::legacy::get_ftp_file(arg1, arg2, arg3)
}
