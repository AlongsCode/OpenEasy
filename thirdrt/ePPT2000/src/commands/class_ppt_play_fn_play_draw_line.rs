//! 命令 47「画线」 (DrawLine)
//! 所属数据类型: 2「PPT播放」

#[edk::edk_cmd(
    name = "画线",
    eg = "DrawLine",
    owner_type = 2,
    explain = "在幻灯片放映的时候在当前幻灯片上画线",
    symbol = "eppt2000_fnPlay_DrawLine",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "起点横坐标", explain = "线的起点相对于幻灯片左上角的横坐标，磅为单位")] arg1: i32,
    #[arg(name = "起点纵坐标", explain = "线的起点相对于幻灯片左上角的纵坐标，磅为单位")] arg2: i32,
    #[arg(name = "终点横坐标", explain = "线的终点相对于幻灯片左上角的横坐标，磅为单位")] arg3: i32,
    #[arg(name = "终点纵坐标", explain = "线的终点相对于幻灯片左上角的纵坐标，磅为单位")] arg4: i32,
    #[arg(name = "宽度", explain = "线条的宽度，磅为单位")] arg5: i32,
) -> bool {
    let _ = arg5;
    unsafe { crate::runtime::with_play_mut(unit, |p| p.draw_line(arg1, arg2, arg3, arg4)).unwrap_or(false) }
}
