//! 命令 16「保存」 (保存文件)
//! 所属数据类型: 1「Excel工作簿」

#[edk::edk_cmd(
    name = "保存",
    eg = "保存文件",
    owner_type = 1,
    explain = "用一个新的文件名及默认格式来保存指定文档",
    symbol = "eexcel2000_fnWorkbook_SaveAs",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "要保存的Excel文件名")] filename: &str,
) {
    unsafe {
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.save_as(filename));
    }
}
