//! 命令 27「添加单色背景」 (AddSolidBkg)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加单色背景",
    eg = "AddSolidBkg",
    owner_type = 1,
    explain = "将幻灯片背景改变为单色背景。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddSolidBkg",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "颜色", explain = "RGB颜色")] arg1: i32,
    #[arg(name = "过渡样式", explain = "过渡样式，使用枚举常量\"过渡样式\"")] arg2: i32,
    #[arg(name = "过渡变量", explain = "可为 1 到 4 之间的值")] arg3: i32,
    #[arg(name = "过渡程度", explain = "过渡的程度。可为 0.0（暗）到 1.0（亮）之间的值")] arg4: f32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_solid_bkg(arg1, arg2, arg3, arg4)).unwrap_or(false) }
}
