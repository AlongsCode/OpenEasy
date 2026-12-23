//! 命令 8「关闭系统」 (ExitWindows)

#[edk::edk_cmd(
    name = "关闭系统",
    eg = "ExitWindows",
    category = 3,
    explain = "本命令可以执行关机、重启、注销等Windows系统操作。成功返回真，失败返回假",
    os = edk::abi::OsFlag::NONE,
    symbol = "shell_fnExitWindows",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "关闭方式",
        explain = "本参数可以为以下常量值之一： 1: #关机;  2: #重启;  3: #注销; 4: #休眠  5: #冬眠。 注意在Windows95/98/ME下冬眠等同于休眠"
    )]
    arg1: i32,
    #[arg(
        name = "是否强制执行",
        explain = "本参数指定是否不等待当前正在运行的所有软件正常结束而立即执行指定的操作。如果本参数被省略，默认值为假"
    )]
    arg2: Option<bool>,
) -> bool {
    crate::platform::exit_windows(arg1, arg2.unwrap_or_default())
}
