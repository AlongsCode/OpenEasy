//! 命令 0「创建」 (Create)
//! 所属数据类型: 0「PPT程序」

#[edk::edk_cmd(
    name = "创建",
    eg = "Create",
    owner_type = 0,
    explain = "创建PowerPoint程序对象，本对象原有内容将被释放。成功返回真，否则返回假。注意：在本支持库的任何操作前，必须要先使用本方法创建",
    symbol = "eppt2000_fnApp_Create",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
) -> bool {
    unsafe { crate::runtime::with_app_mut(unit, |app| app.create().is_ok()).unwrap_or(false) }
}
