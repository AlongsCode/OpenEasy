//! 命令 3「退出」 (Quit)
//! 所属数据类型: 0「Excel程序」

#[edk::edk_cmd(
    name = "退出",
    eg = "Quit",
    owner_type = 0,
    explain = "退出Excel程序",
    symbol = "eexcel2000_fnApp_Quit",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_app_mut(unit, |app| app.quit());
    }
}
