//! 命令 1「查询快捷方式」 (GetShortCut)

#[edk::edk_cmd(
    name = "查询快捷方式",
    eg = "GetShortCut",
    explain = "本命令从指定快捷方式文件中获取该快捷方式所指向的文件路径名，如果该文件不是快捷方式文件或执行失败则返回空文本",
    os = edk::abi::OsFlag::NONE,
    symbol = "shell_fnGetShortCut",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "快捷方式文件名",
        explain = "如果文件名不包含后缀，将自动加上“.lnk”后缀名"
    )]
    arg1: &str,
) -> String {
    crate::platform::shortcut_target(arg1)
}
