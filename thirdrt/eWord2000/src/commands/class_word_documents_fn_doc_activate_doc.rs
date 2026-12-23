//! 命令 17「激活文档」 (ActivateDoc)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "激活文档",
    eg = "ActivateDoc",
    owner_type = 1,
    explain = "激活文档对象",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw()),
    symbol = "eword2000_fnDoc_ActivateDoc",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.activate_doc()); }
}
