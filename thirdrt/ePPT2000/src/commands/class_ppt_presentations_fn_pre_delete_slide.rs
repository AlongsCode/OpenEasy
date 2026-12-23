//! 命令 20「删除幻灯片」 (DeleteSlide)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "删除幻灯片",
    eg = "DeleteSlide",
    owner_type = 1,
    explain = "删除指定的幻灯片。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_DeleteSlide",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "索引", explain = "要删除的幻灯片的索引")] arg1: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.delete_slide(arg1)).unwrap_or(false) }
}
