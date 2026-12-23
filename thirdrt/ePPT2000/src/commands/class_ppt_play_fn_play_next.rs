//! 命令 43「下一张」 (Next)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "下一张",
    eg = "Next",
    owner_type = 2,
    explain = "切换到下一张幻灯片",
    symbol = "eppt2000_fnPlay_Next",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.next()).unwrap_or(false) }
}
