//! 命令 30「修改表」 (change_table)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "修改表",
    eg: "change_table",
    explain: "修改一个表，注：只能做“修改类型”中指定的操作。成功返回真，失败返回假",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "mysql_elib_mysql_change_table",
    args: [
        edk::edk_arg!("MySql句柄", SDT_PTR, ArgState::NONE, "本参数必须是本进程调用“连接MySql”命令得到的返回值"),
        edk::edk_arg!("表名", SDT_TEXT, ArgState::NONE, "本参数是将要修改表的表名，如果为中文表名请在表名两边加“`”，如：`姓名`"),
        edk::edk_arg!("更改信息表", local_type(1), ArgState::NONE, "本参数记录了新表的相关信息"),
        edk::edk_arg!("字段信息", local_type(0), ArgState::NONE, "本参数在修改类型为#增加字段或#修改字段时使用"),
        edk::edk_arg!("修改类型", SDT_INT, ArgState::NONE, "本参数是#增加字段，#修改字段#，#删除字段，#增加索引，#删除索引，#增加主键，#删除主键其中之一"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_change_table(ret, args);
}
