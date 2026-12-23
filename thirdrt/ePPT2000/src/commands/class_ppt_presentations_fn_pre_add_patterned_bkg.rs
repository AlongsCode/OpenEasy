//! 命令 30「添加图案背景」 (AddPatternedBkg)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "添加图案背景",
    eg = "AddPatternedBkg",
    owner_type = 1,
    explain = "将幻灯片背景改变为指定预设图案。注意：本方法的返回值，不具有实际意义。保留此返回值只是为了以后扩展本方法功能用。",
    symbol = "eppt2000_fnPre_AddPatternedBkg",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "图案", explain = "指定填充使用的图案。可为任意的 MsoPatternType 常数(参阅PowerPoint2000开发文档)，为-2 ~ 48 (无0和-1)的整数")] arg1: i32,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.add_patterned_bkg(arg1)).unwrap_or(false) }
}
