//! 命令 16「关闭」 (Close)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "关闭",
    eg = "Close",
    owner_type = 1,
    explain = "关闭文稿集(Presentations)对象，但是不关闭程序",
    symbol = "eppt2000_fnPre_Close",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.close()).unwrap_or(false) }
}
