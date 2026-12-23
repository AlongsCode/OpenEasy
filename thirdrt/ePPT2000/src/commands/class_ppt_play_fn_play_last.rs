//! 命令 42「到尾张」 (Last)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "到尾张",
    eg = "Last",
    owner_type = 2,
    explain = "切换到最后一张幻灯片",
    symbol = "eppt2000_fnPlay_Last",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.last()).unwrap_or(false) }
}
