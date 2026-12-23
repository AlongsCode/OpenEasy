//! 命令 4「激活窗口」 (ActivateWindow)
//! 所属数据类型: 0「Word程序」

#[edk::edk_cmd(
    name = "激活窗口",
    eg = "ActivateWindow",
    owner_type = 0,
    explain = "激活Word程序的窗口",
    symbol = "eword2000_fnApp_Activate",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) {
    unsafe { let _ = crate::runtime::with_app_mut(unit, |app| app.activate()); }
}
