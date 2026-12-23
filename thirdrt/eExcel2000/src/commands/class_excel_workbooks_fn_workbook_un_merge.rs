//! 命令 27「解除合并」 (UnMerge)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "解除合并",
    eg = "UnMerge",
    owner_type = 1,
    explain = "解除合并单元格，范围由属性“首单元格”“尾单元格”指定",
    symbol = "eexcel2000_fnWorkbook_UnMerge",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.unmerge_range());
    }
}
