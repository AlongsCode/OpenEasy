//! 命令 14「打印预览」 (PrintPreview)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "打印预览",
    eg = "PrintPreview",
    owner_type = 1,
    explain = "在打印预览和视图方式之间进行切换",
    symbol = "eword2000_fnDoc_PrintPreview",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.print_preview()); }
}
