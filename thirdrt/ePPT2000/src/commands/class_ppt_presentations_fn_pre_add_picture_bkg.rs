//! 命令 32「添加背景图」 (AddPictureBkg)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加背景图",
    eg = "AddPictureBkg",
    owner_type = 1,
    explain = "将幻灯片背景改变为指定图片，支持的图片格式请参见PowerPoint应用程序 \"格式/背景/填充效果/图片/选择图片\"菜单命令，支持大部分流行的图片格式。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddPictureBkg",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "图片文件名")] arg1: &str,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_picture_bkg(arg1)).unwrap_or(false) }
}
