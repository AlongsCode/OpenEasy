//! 命令 18「应用模板」 (ApplyTemplate)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "应用模板",
    eg = "ApplyTemplate",
    owner_type = 1,
    explain = "对当前文稿应用设计模板",
    symbol = "eppt2000_fnPre_ApplyTemplate",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "模板名称", explain = "指定设计模板的名称")] arg1: &str,
) -> bool {
    unsafe { crate::runtime::with_pre_mut(unit, |pre| pre.apply_template(arg1)).unwrap_or(false) }
}
