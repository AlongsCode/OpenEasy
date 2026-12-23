//! 命令 17「查找记录」 (mysql_select)

#[edk::edk_cmd(
    name = "查找记录",
    eg = "mysql_select",
    explain = "查找满足条件的记录，返回记录集句柄。注意执行这条语句后不需要再执行“取记录集”命令，如果为中文字段名请在字段名两边加“`”，如：`姓名`",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_select",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是您要查询的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "字段名", explain = "本参数是您要查询的表中字段的名称，可以使用逗号连接多个字段，如果为*号则表示查询所有字段。例子1 单个字段 name  例子2 多个字段 name,email,id  例子3 所有字段 *")] arg3: &str,
    #[arg(name = "查找条件", explain = "本参数是您要查询的条件。例子1 如果您要查找name的值为jack的记录 name='jack' 例子2 如果您要查找name的值为jack并且id的值为2的记录 name='jack' and id=2 例子3 如果您要查找name的值为jack或者id的值为2的记录 name='jack' or id=2")] arg4: &str,
    #[arg(name = "排序条件", explain = "本参数是排序的条件，ASC为升序，DESC为降序。例如要对name字段进行降序排序: name DESC ")] arg5: &str,
) -> edk::UIntPtr {
    crate::runtime::select(arg1, arg2, arg3, arg4, arg5)
}
