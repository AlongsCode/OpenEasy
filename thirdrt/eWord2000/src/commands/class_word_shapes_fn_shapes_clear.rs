//! 命令 26「释放」 (Release)
//! 所属数据类型: 2「Word图形」

#[edk::edk_cmd(
    name = "释放",
    eg = "Release",
    owner_type = 2,
    explain = "将本对象释放。再次使用的时候需再次使用\"置文档\"方法",
    symbol = "eword2000_fnShapes_Clear",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_shapes_mut(unit, |s| s.clear()); }
}
