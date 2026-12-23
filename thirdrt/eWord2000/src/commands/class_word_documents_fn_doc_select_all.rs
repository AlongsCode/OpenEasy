//! 命令 19「全选」 (SelectAll)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "全选",
    eg = "SelectAll",
    owner_type = 1,
    explain = "选定文档里全部内容",
    symbol = "eword2000_fnDoc_SelectAll",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.select_all()); }
}
