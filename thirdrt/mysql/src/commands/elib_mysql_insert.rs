//! 命令 18「增加记录」 (insert)

#[edk::edk_cmd(
    name = "增加记录",
    eg = "insert",
    explain = "写入信息到新记录的指定字段，执行成功返回真，失败返回假",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_insert",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是您要写入新记录的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "赋值语句", explain = "本参数是您要执行的赋值语句。例如增加一条记录并且为字段name与email分别赋予值“jack”、“jack@126.com”: name='jack',email='jack@126.com'，如果为中文字段名请在字段名两边加“`”，如：`姓名`")] arg3: &str,
) -> bool {
    crate::runtime::insert(arg1, arg2, arg3)
}
