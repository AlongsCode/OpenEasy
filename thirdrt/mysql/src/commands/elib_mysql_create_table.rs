//! 命令 29「创建表」 (create_table)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建表",
    eg: "create_table",
    explain: "创建一个表。成功返回真，失败返回假",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "mysql_elib_mysql_create_table",
    args: [
        edk::edk_arg!("MySql句柄", SDT_PTR, ArgState::NONE, "本参数必须是本进程调用“连接MySql”命令得到的返回值"),
        edk::edk_arg!("表名", SDT_TEXT, ArgState::NONE, "本参数是将要创建的表的名称，如果为中文表名请在表名两边加“`”，如：`姓名表`"),
        edk::edk_arg!("字段信息表", local_type(0), ArgState::RECEIVE_ARRAY_DATA, "本参数是由字段信息类型组成的数组，这个数组中最多有一个类型为#字段附加类型的元素"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_create_table(ret, args);
}
