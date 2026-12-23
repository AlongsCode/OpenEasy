//! 命令 0「XP风格」 (SetXP)

#[edk::edk_cmd(
    name = "XP风格",
    eg = "SetXP",
    explain = "设置当前应用程序的所有窗口组件风格为XP界面风格，成功返回真，失败返回假",
    symbol = "xplib_fnSetXP",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "风格类型", explain = "本参数可以为以下常量值之一: 0.#无风格;  1.#蓝色风格;  2.#绿色风格;  3.#银色风格")] arg1: i32,
) -> bool {
    crate::theme::set(arg1)
}
