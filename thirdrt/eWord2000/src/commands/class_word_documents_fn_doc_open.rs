//! 命令 12「打开」 (Open)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "打开",
    eg = "Open",
    owner_type = 1,
    explain = "打开指定的Word文档，成功返回真，失败返回假",
    symbol = "eword2000_fnDoc_Open",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "文件名", explain = "要打开的Word文件名")] arg1: &str,
) -> bool {
    unsafe { crate::runtime::with_documents_mut(unit, |d| d.open(arg1)).unwrap_or(false) }
}
