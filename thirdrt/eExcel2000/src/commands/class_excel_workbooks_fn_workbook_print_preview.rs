//! 命令 17「打印预览」 (PrintPreview)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "打印预览",
    eg = "PrintPreview",
    owner_type = 1,
    explain = "以打印效果显示",
    symbol = "eexcel2000_fnWorkbook_PrintPreview",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.print_preview());
    }
}
