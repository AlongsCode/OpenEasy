//! 命令 21「删除全部幻灯片」 (DeleteAllSlides)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "删除全部幻灯片",
    eg = "DeleteAllSlides",
    owner_type = 1,
    explain = "删除当前文稿中的全部幻灯片。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_DeleteAllSlide",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.delete_all_slides()).unwrap_or(false) }
}
