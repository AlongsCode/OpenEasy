//! 命令 0「设置MySql目录」 (path)

#[edk::edk_cmd(
    name = "设置MySql目录",
    eg = "path",
    explain = "设置MySql的安装目录。如果返回假，您将不能使用本支持库提供的函数。并且这说明了没有在您提供的路径中找到MYSQL,请您检查安装路径，如果没有安装MYSQL请您到 http://www.mysql.com 下载",
    state = edk::abi::CommandState(edk::abi::CommandState::HIDDEN.raw() | edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_set_mysql_path",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql的安装目录", explain = "本参数的作用是设置MYSQL的安装目录的。请输入您安装mysql的目录，如: c:\\mysql")] arg1: &str,
) -> bool {
    let _ = arg1;
    true
}
