//! 命令 46「擦除笔迹」 (EraseDrawing)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "擦除笔迹",
    eg = "EraseDrawing",
    owner_type = 2,
    explain = "擦除幻灯片放映时画入的笔迹",
    symbol = "eppt2000_fnPlay_EraseDrawing",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.erase_drawing()).unwrap_or(false) }
}
