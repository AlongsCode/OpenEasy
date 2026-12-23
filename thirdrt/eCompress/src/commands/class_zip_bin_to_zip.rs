//! 命令 1「字节集压缩」 (BinToZip)
//! 所属数据类型: 0「ZIP压缩」

#[edk::edk_cmd(
    name = "字节集压缩",
    eg = "BinToZip",
    owner_type = 0,
    explain = "将字节集压缩到ZIP文件。返回1为成功，0为失败，-1为参数错误",
    os = edk::abi::OsFlag::WINDOWS,
    symbol = "ecompress_BinToZip",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "字节集", explain = "本参数提供需要压缩的数据")] arg1: &[u8],
    #[arg(name = "ZIP文件名", explain = "本参数指定要压缩到的ZIP文件名")] arg2: &str,
    #[arg(
        name = "压缩包内文件名",
        explain = "本参数提供被压缩数据在 ZIP 压缩包文件内的记录文件名"
    )]
    arg3: &str,
) -> i32 {
    #[cfg(windows)]
    return crate::archive::status(crate::archive::bytes(
        arg1,
        arg2,
        arg3,
        crate::archive::utf8(),
    ));
    #[cfg(not(windows))]
    0
}
