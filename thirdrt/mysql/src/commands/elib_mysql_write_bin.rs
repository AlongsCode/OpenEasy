//! 命令 46「写字节集字段」 (write_bin)

#[edk::edk_cmd(
    name = "写字节集字段",
    eg = "write_bin",
    explain = "写字节集字段。本命令只用于写字段类型为字节集的字段，如果条件参数为空(或空字符串)则增加一条新记录，如果条件参数为一个条件字符串则更新符合条件的记录。注意:一次写入数据的大小MYSQL做了限制，如果需要改动请参考相应MYSQL手册，对MYSQL服务器进行调整",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_write_bin",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
    #[arg(name = "表名", explain = "本参数是您要更新数据的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名`")] arg2: &str,
    #[arg(name = "字段名", explain = "本参数是待写入字段名称，注意此字段的字段类型必须是字节集，如果为中文字段名请在字段名两边加“`”")] arg3: &str,
    #[arg(name = "条件", explain = "本参数是查找符合条件的记录。如果为“”空字符串那么将添加一条记录。例如当字段name的内容“jack”时更新记录: name='jack'，如果为中文字段名请在字段名两边加“`”")] arg4: Option<&str>,
    #[arg(name = "字节集", explain = "本参数是待写入的字节集：如果本参数被省略且对应字段可以为NULL，则将该字段值置为NULL；如果本参数未被省略且为空字节集，则将该字段值清空。")] arg5: Option<&[u8]>,
) -> bool {
    crate::runtime::write_bin(arg1, arg2, arg3, arg4, arg5)
}
