//! 命令 15「关闭打印预览」 (ClosePrintPreview)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "关闭打印预览",
    eg = "ClosePrintPreview",
    owner_type = 1,
    explain = "将指定文档从打印预览状态切换回在此之前的视图方式。如果指定文档未处于打印预览状态，将导致一个错误",
    symbol = "eword2000_fnDoc_ClosePrintPreview",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.close_print_preview()); }
}
