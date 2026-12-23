//! 命令 3「取进度提示」 (GetZipText)
//! 所属数据类型: 0「ZIP压缩」

#[edk::edk_cmd(
    name = "取进度提示",
    eg = "GetZipText",
    owner_type = 0,
    explain = "当压缩进度或解压缩进度事件被触发的时候，可以使用这个方法获得压缩/解压缩过程中的文字提示信息",
    os = edk::abi::OsFlag::WINDOWS,
    symbol = "ecompress_GetZipInfo",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) -> String {
    #[cfg(windows)]
    return crate::component::hint();
    #[cfg(not(windows))]
    String::new()
}
