//! 命令 6「释放」 (Release)
//! 所属数据类型: 1「PPT文稿」

#[edk::edk_cmd(
    name = "释放",
    eg = "Release",
    owner_type = 1,
    explain = "将本对象释放。再次使用的时候需再次使用\"置程序\"方法",
    symbol = "eppt2000_fnPre_Clear",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_pre_mut(unit, |pre| pre.clear()); }
}
