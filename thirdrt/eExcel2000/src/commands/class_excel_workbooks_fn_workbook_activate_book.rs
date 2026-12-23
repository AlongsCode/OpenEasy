//! 命令 20「激活工作簿」 (ActivateBook)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "激活工作簿",
    eg = "ActivateBook",
    owner_type = 1,
    explain = "激活工作簿",
    symbol = "eexcel2000_fnWorkbook_ActivateBook",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.activate_book());
    }
}
