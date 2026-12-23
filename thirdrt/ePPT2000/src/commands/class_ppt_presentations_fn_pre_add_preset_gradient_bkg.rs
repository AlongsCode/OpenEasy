//! 命令 29「添加预设背景」 (AddPresetGradientBkg)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加预设背景",
    eg = "AddPresetGradientBkg",
    owner_type = 1,
    explain = "将幻灯片背景改变为预设背景。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddPresetGradientBkg",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "过渡样式", explain = "过渡样式，使用枚举常量\"过渡样式\"")] arg1: i32,
    #[arg(name = "预设过渡", explain = "预设过渡样式，可为以下 MsoPresetGradientType 常数之一(参见PowerPoint2000开发文档)，为-2 ~ 24 (无0和-1)的整数")] arg2: i32,
    #[arg(name = "过渡变量", explain = "可为 1 到 4 之间的值")] arg3: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_preset_gradient_bkg(arg1, arg2, arg3)).unwrap_or(false) }
}
