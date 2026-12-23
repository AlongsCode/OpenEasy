//! 命令 29「自动调整」 (AutoFit)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "自动调整",
    eg = "AutoFit",
    owner_type = 1,
    explain = "自动调整单元格列宽，范围由属性“首单元格”“尾单元格”指定",
    symbol = "eexcel2000_fnWorkbook_AutoFit",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.auto_fit());
    }
}
