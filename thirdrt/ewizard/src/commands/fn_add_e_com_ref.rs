//! 命令 14「添加模块引用」 (AddEComRef)

#[edk::edk_cmd(
    name = "添加模块引用",
    eg = "AddEComRef",
    explain = "增加对指定易模块文件的引用到程序中",
    symbol = "ewizard_fnAddEComRef",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "模块文件路径名", explain = "本参数提供欲添加引用的模块文件路径名。如果以“$”字符开始，表示后面是基于易语言系统模块目录的相对路径。如：$classlib\\d3d.ec，代表在易语言系统模块目录下classlib子目录中的d3d.ec模块文件")] arg1: &str,
) {
    crate::edits::add(14,arg1,"","")
}
