//! 命令 15「删除模块引用」 (RemoveEComRef)

#[edk::edk_cmd(
    name = "删除模块引用",
    eg = "RemoveEComRef",
    explain = "删除程序中对指定易模块文件的引用",
    symbol = "ewizard_fnRemoveEComRef",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "模块文件名", explain = "本参数提供欲删除引用的不带路径易模块文件名")] arg1: &str,
) {
    crate::edits::add(15,arg1,"","")
}
