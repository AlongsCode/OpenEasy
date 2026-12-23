//! 命令 22「删除表格」 (DeleteSheet)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "删除表格",
    eg = "DeleteSheet",
    owner_type = 1,
    explain = "删除由“表格序号”属性指定的当前表格",
    symbol = "eexcel2000_fnWorkbook_DeleteSheet",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.delete_sheet());
    }
}
