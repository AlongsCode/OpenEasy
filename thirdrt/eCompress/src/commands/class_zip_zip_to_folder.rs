//! 命令 2「解压」 (ZipToFolder)
//! 所属数据类型: 0「ZIP压缩」

#[edk::edk_cmd(
    name = "解压",
    eg = "ZipToFolder",
    owner_type = 0,
    explain = "将ZIP文件解压缩到一个文件夹中。返回1为成功，0为失败，-1为参数错误",
    os = edk::abi::OsFlag::WINDOWS,
    symbol = "ecompress_ZipToFolder",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(
        name = "ZIP文件名",
        explain = "本参数提供欲解压缩的ZIP文件名，如果该文件不存在将出错"
    )]
    arg1: &str,
    #[arg(
        name = "文件夹名",
        explain = "本参数提供欲将ZIP压缩包内文件解压缩到的文件夹名称"
    )]
    arg2: &str,
) -> i32 {
    #[cfg(windows)]
    return crate::archive::status(crate::archive::unpack(
        arg1,
        arg2,
        crate::archive::utf8(),
        &mut |percent, name| crate::component::progress(unit, 1, percent, name),
    ));
    #[cfg(not(windows))]
    0
}
