//! 命令 41「到首张」 (First)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "到首张",
    eg = "First",
    owner_type = 2,
    explain = "切换到第一张幻灯片",
    symbol = "eppt2000_fnPlay_First",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.first()).unwrap_or(false) }
}
