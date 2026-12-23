//! 命令 6「释放」 (Release)
//! 所属数据类型: 1「Word文档集」

#[edk::edk_cmd(
    name = "释放",
    eg = "Release",
    owner_type = 1,
    explain = "将本对象释放。再次使用的时候需再次使用\"置程序\"方法。",
    symbol = "eword2000_fnDoc_Clear",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_documents_mut(unit, |d| d.clear()); }
}
