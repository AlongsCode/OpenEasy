//! 命令 0「创建快捷方式」 (CreateShortCut)

#[edk::edk_cmd(
    name = "创建快捷方式",
    eg = "CreateShortCut",
    explain = "本命令建立指定的快捷方式文件，成功返回真，失败返回假",
    os = edk::abi::OsFlag::NONE,
    symbol = "shell_fnCreateShortCut",
    const_name = CMD
)]
pub fn implement(
    #[arg(
        name = "快捷方式文件名",
        explain = "如果文件名不包含后缀，将自动加上“.lnk”后缀名"
    )]
    arg1: &str,
    #[arg(
        name = "指向文件路径",
        explain = "本参数提供快捷方式所指向文件的全路径名"
    )]
    arg2: &str,
    #[arg(
        name = "备注信息",
        explain = "本参数提供对应此快捷方式的描述文本信息，如果被省略，默认为空文本"
    )]
    arg3: Option<&str>,
    #[arg(
        name = "命令行文本",
        explain = "本参数提供启动快捷方式指向文件时附加的命令行文本，如果被省略，默认为空文本"
    )]
    arg4: Option<&str>,
    #[arg(
        name = "工作目录",
        explain = "本参数提供启动快捷方式指向文件时所需预置的工作目录，如果被省略，默认为空文本"
    )]
    arg5: Option<&str>,
) -> bool {
    crate::platform::create_shortcut(arg1, arg2, arg3, arg4, arg5)
}
