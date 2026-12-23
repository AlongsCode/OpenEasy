//! 命令 4「激活窗口」 (ActivateApp)
//! 所属数据类型: 0「Excel程序」

#[edk::edk_cmd(
    name = "激活窗口",
    eg = "ActivateApp",
    owner_type = 0,
    explain = "激活Excel程序窗口，可能有时不起作用",
    symbol = "eexcel2000_fnApp_Activate",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_app_mut(unit, |app| app.activate());
    }
}
