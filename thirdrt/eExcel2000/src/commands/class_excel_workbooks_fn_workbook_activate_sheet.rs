//! 命令 19「激活表格」 (ActivateSheet)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "激活表格",
    eg = "ActivateSheet",
    owner_type = 1,
    explain = "激活由“表格序号”属性指定的当前表格",
    symbol = "eexcel2000_fnWorkbook_ActivateSheet",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.activate_sheet());
    }
}
