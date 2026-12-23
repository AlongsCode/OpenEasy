//! 命令 38「放映」 (Play)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "放映",
    eg = "Play",
    owner_type = 2,
    explain = "放映幻灯片",
    symbol = "eppt2000_fnPlay_Play",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.play()).unwrap_or(false) }
}
