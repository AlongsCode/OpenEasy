//! 命令 45「设放映指针」 (SetPointer)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "设放映指针",
    eg = "SetPointer",
    owner_type = 2,
    explain = "设幻灯片片放映时的指针",
    symbol = "eppt2000_fnPlay_SetPointer",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "指针类型", explain = "指针类型，使用枚举常量\"指针类型\"")] arg1: i32,
    #[arg(name = "指针颜色", explain = "RGB颜色")] arg2: i32,
) -> bool {
    unsafe { crate::runtime::with_play_mut(unit, |p| p.set_pointer(arg1, arg2)).unwrap_or(false) }
}
