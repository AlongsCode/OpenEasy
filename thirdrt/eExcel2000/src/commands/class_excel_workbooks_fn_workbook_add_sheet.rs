//! 命令 21「新增表格」 (AddSheet)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "新增表格",
    eg = "AddSheet",
    owner_type = 1,
    symbol = "eexcel2000_fnWorkbook_AddSheet",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.add_sheet());
    }
}
