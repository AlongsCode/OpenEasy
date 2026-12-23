//! 命令 44「上一张」 (Previous)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "上一张",
    eg = "Previous",
    owner_type = 2,
    explain = "切换到上一张幻灯片",
    symbol = "eppt2000_fnPlay_Previous",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.previous()).unwrap_or(false) }
}
