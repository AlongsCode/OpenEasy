//! 命令 11「删除模板变量」 (RemoveTemplateVar)

#[edk::edk_cmd(
    name = "删除模板变量",
    eg = "RemoveTemplateVar",
    explain = "删除先前所定义的模板变量",
    symbol = "ewizard_fnRemoveTemplateVar",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "模板变量名称")] arg1: &str,
) {
    crate::edits::add(11,arg1,"","")
}
