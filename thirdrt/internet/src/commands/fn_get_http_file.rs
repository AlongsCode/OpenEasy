//! 命令 7「HTTP读文件」 (GetHttpFile)

#[edk::edk_cmd(
    name = "HTTP读文件",
    eg = "GetHttpFile",
    category = 2,
    explain = "获取互联网上指定HTTP地址处的网页或数据文件，返回文件内容字节集",
    os = edk::abi::OsFlag::ALL,
    symbol = "internet_fnGetHttpFile",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "HTTP文件地址", explain = "本参数指定欲读取文件在互联网上的HTTP地址（即URL）")] arg1: &str,
) -> edk::Bytes {
    edk::Bytes::from(crate::legacy::get_http_file(arg1))
}
