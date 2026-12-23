//! 命令 13「保存」 (SaveAs)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "保存",
    eg = "SaveAs",
    owner_type = 1,
    explain = "用一个新的文件名及默认格式来保存指定文档",
    symbol = "eword2000_fnDoc_SaveAs",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "要保存的Word文件名")] arg1: &str,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.save_as(arg1)); }
}
