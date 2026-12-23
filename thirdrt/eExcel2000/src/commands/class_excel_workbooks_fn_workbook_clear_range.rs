//! 命令 25「清空」 (ClearRange)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "清空",
    eg = "ClearRange",
    owner_type = 1,
    explain = "清空单元格内容，范围由属性“首单元格”“尾单元格”指定",
    symbol = "eexcel2000_fnWorkbook_ClearRange",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.clear_range());
    }
}
