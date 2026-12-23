//! 命令 1「释放」 (Release)
//! 所属数据类型: 0「Excel程序」

#[edk::edk_cmd(
    name = "释放",
    eg = "Release",
    owner_type = 0,
    explain = "将本对象释放。再次使用的时候需再次使用\"创建\"方法创建",
    symbol = "eexcel2000_fnApp_Clear",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_app_mut(unit, |app| app.clear());
    }
}
