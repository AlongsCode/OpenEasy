//! 命令 15「关闭」 (CloseExcel)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "关闭",
    eg = "Close",
    owner_type = 1,
    explain = "关闭所有当前打开的Excel文档",
    symbol = "eexcel2000_fnWorkbook_Close",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.close());
    }
}
