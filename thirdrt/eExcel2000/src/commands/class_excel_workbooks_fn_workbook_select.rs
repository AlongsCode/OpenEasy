//! 命令 28「选定」 (Select)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "选定",
    eg = "Select",
    owner_type = 1,
    explain = "选定单元格，范围由属性“首单元格”“尾单元格”指定",
    symbol = "eexcel2000_fnWorkbook_Select",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.select_range());
    }
}
