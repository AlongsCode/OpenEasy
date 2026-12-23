//! 命令 2「浏览文件夹」 (BrowseForFolder)

#[edk::edk_cmd(
    name = "浏览文件夹",
    eg = "BrowseForFolder",
    category = 2,
    explain = "打开一个对话框，浏览系统中存在的所有文件夹，返回被选定文件夹的路径名，如果未选中任何文件夹，则返回空文本",
    os = edk::abi::OsFlag::NONE,
    symbol = "shell_fnBrowseForFolder",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "标题", explain = "本参数提供显示在对话框上部的标题文本")] arg1: &str,
    #[arg(
        name = "是否包含文件",
        explain = "本参数指定是否在浏览框中同时列出文件名。如果被省略，默认值为假"
    )]
    arg2: Option<bool>,
) -> String {
    crate::platform::browse(arg1, arg2.unwrap_or_default())
}
