//! 命令 28「添加双色背景」 (AddTwoColorGradientBkg)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加双色背景",
    eg = "AddTwoColorGradientBkg",
    owner_type = 1,
    explain = "将幻灯片背景改变为双色背景。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddTwoColorGradientBkg",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "过渡样式", explain = "过渡样式，使用枚举常量\"过渡样式\"")] arg1: i32,
    #[arg(name = "颜色1", explain = "颜色1，RGB颜色")] arg2: i32,
    #[arg(name = "颜色2", explain = "颜色2，RGB颜色")] arg3: i32,
    #[arg(name = "过渡变量", explain = "可为 1 到 4 之间的值")] arg4: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_two_color_gradient_bkg(arg1, arg2, arg3, arg4)).unwrap_or(false) }
}
