//! 命令 19「更新记录」 (update)

#[edk::edk_cmd(
    name = "更新记录",
    eg = "update",
    explain = "更新指定字段的数据，更新成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_update",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是您要更新数据的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "赋值语句", explain = "本参数是您要执行的赋值语句。例如为字段name与email分别赋予值“sun”、“sun@126.com”: name='sun',email='sun@126.com'，如果为中文字段名请在字段名两边加“`”，如：`姓名`")] arg3: &str,
    #[arg(name = "条件", explain = "本参数是查找符合条件的记录。如果为“”空字符串那么将更新所有记录。例如当字段name的内容“jack”时更新记录: name='jack'")] arg4: &str,
) -> bool {
    crate::runtime::update(arg1, arg2, arg3, arg4)
}
