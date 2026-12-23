//! 命令 39「结束」 (Quit)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "结束",
    eg = "Quit",
    owner_type = 2,
    explain = "结束放映幻灯片",
    symbol = "eppt2000_fnPlay_Quit",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_play_mut(unit, |p| p.quit()); }
}
