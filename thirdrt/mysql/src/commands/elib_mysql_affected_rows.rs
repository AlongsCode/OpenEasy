//! 命令 51「取影响行数」 (affected_rows)

#[edk::edk_cmd(
    name = "取影响行数",
    eg = "affected_rows",
    explain = "返回一个长整数，表示刚才某个非查询SQL语句（update,delete,insert）执行后所影响到的记录数，即：返回上次UPDATE更改的行数，上次DELETE删除的行数，或上次INSERT语句插入的行数。返回值大于0表明受影响或检索的行数；返回值为0表示UPDATE语句未更新记录，在查询中没有与WHERE匹配的行，或未执行查询；返回值为-1表示未取到实际影响行数。",
    state = edk::abi::CommandState(edk::abi::CommandState::OS_WIN.raw() | edk::abi::CommandState::OS_LINUX.raw()),
    symbol = "mysql_elib_mysql_affected_rows",
    const_name = CMD
)]
pub fn implement(
    #[arg(name = "MySql句柄", explain = "本参数必须是本进程调用“连接MySql”命令得到的返回值")] arg1: edk::UIntPtr,
) -> i64 {
    crate::runtime::affected_rows(arg1)
}
