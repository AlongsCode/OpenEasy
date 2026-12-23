//! 命令 7「取特定目录」 (GetSpecialFolderPath)

#[edk::edk_cmd(
    name = "取特定目录",
    eg = "GetSpecialFolderPath",
    category = 3,
    explain = "本命令返回指定的Windows系统特定目录，所返回目录名以“\\”符号结束，如失败返回空文本",
    os = edk::abi::OsFlag::NONE,
    symbol = "shell_fnGetSpecialFolderPath",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "欲获取目录类型",
        explain = "本参数指定欲获取目录的类型，可以为以下常量值之一： 1: #我的文档;  2: #我的收藏夹;  3: #系统桌面;  4: #系统字体;  5: #开始菜单组;  6: #程序菜单组;  7: #启动菜单组;  8: #程序数据目录;  9: #Windows安装目录;  10: #Windows系统目录;  11: #临时文件目录"
    )]
    arg1: i32,
) -> String {
    crate::platform::special_folder(arg1)
}
