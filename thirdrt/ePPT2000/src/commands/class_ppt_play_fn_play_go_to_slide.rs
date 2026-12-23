//! 命令 40「切换」 (GoToSlide)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "切换",
    eg = "GoToSlide",
    owner_type = 2,
    explain = "使用幻灯片索引切换到指定的幻灯片",
    symbol = "eppt2000_fnPlay_GoToSlide",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "索引", explain = "要切换的数字索引，该索引必须为指向一个已存在的幻灯片")] arg1: i32,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.goto_slide(arg1)).unwrap_or(false) }
}
