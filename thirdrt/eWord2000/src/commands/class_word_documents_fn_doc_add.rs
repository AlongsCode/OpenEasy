//! 命令 11「添加文档」 (Add)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "添加文档",
    eg = "Add",
    owner_type = 1,
    explain = "向已打开文档的集合中添加一篇新的空白文档，成功返回真，失败返回假",
    symbol = "eword2000_fnDoc_Add",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_documents_mut(unit, |d| d.add_document()).unwrap_or(false) }
}
