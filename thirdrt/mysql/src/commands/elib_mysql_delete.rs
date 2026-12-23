//! 命令 20「删除记录」 (delete)

#[edk::edk_cmd(
    name = "删除记录",
    eg = "delete",
    explain = "删除一条记录，删除成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_delete",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是您要进行删除操作的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "条件", explain = "本参数是删除符合条件的记录。如果为“”(空字符串)将删除所有记录。例如当字段name的内容为“jack”时删除记录: name='jack',如果为中文字段名请在字段名两边加“`”,如：`姓名`")] arg3: &str,
) -> bool {
    crate::runtime::delete(arg1, arg2, arg3)
}
