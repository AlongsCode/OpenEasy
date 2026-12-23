//! 命令 0「压缩」 (FolderToZip)
//! 所属数据类型: 0「ZIP压缩」

#[edk::edk_cmd(
    name = "压缩",
    eg = "FolderToZip",
    owner_type = 0,
    explain = "将任意一个文件或者文件夹压缩到ZIP文件。返回1为成功，0为失败，-1为参数错误",
    os = edk::abi::OsFlag::WINDOWS,
    symbol = "ecompress_FolderToZip",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(
        name = "源文件夹或文件名",
        explain = "本参数指定欲压缩文件夹或文件的名称，如果不存在将出错"
    )]
    arg1: &str,
    #[arg(name = "ZIP文件名", explain = "本参数指定要压缩到的ZIP文件名")] arg2: &str,
) -> i32 {
    #[cfg(windows)]
    {
        let directory = std::path::Path::new(arg1).is_dir();
        return crate::archive::status(crate::archive::pack(
            arg1,
            arg2,
            crate::archive::utf8(),
            &mut |percent, name| !directory || crate::component::progress(unit, 0, percent, name),
        ));
    }
    #[cfg(not(windows))]
    0
}
