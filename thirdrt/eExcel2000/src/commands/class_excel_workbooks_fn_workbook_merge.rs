//! 命令 26「合并」 (Merge)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "合并",
    eg = "Merge",
    owner_type = 1,
    explain = "合并单元格，范围由属性“首单元格”“尾单元格”指定",
    symbol = "eexcel2000_fnWorkbook_Merge",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.merge_range());
    }
}
