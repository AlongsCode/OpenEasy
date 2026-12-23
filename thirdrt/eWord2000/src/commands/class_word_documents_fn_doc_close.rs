//! 命令 32「关闭」 (Close)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "关闭",
    eg = "Close",
    owner_type = 1,
    explain = "关闭当前文档",
    symbol = "eword2000_fnDoc_Close",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_documents_mut(unit, |d| d.close()).unwrap_or(false) }
}
