//! 命令 14「打开」 (OpenExcel)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "打开",
    eg = "Open",
    owner_type = 1,
    explain = "打开一个存在的Excel文档。成功返回真，失败返回假。",
    symbol = "eexcel2000_fnWorkbook_Open",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "要打开的Excel文件名")] filename: &str,
) -> bool {
    unsafe { crate::runtime::with_workbook_mut(unit, |wb| wb.open(filename)).unwrap_or(false) }
}
