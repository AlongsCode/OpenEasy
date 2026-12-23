//! 命令 6「读字段值」 (fetch_text)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "读字段值",
    eg: "fetch_text",
    explain: "读记录集中当前行的字段内容，字段索引从0开始。读取成功返回真，失败返回假。如果读取成功将把字段中的数据写入结果变量",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "mysql_elib_mysql_fetch_text",
    args: [
        edk::edk_arg!("记录集句柄", SDT_PTR, ArgState::NONE, "本参数必须是本进程调用“取记录集”命令得到的返回值"),
        edk::edk_arg!("字段", SDT_ALL, ArgState::NONE, "本参数指定您想要读取的字段，可以是字段名称或是字段序号"),
        edk::edk_arg!("结果变量", SDT_ALL, ArgState::RECEIVE_VAR, "本参数是存放返回结果的变量，如果字段类型为#MYSQL日期型或#MYSQL时间型或#MYSQL年份型时系统会转换为易语言中的日期时间型，如：字段为#MYSQL时间型，值为“23:33:34”，通过本命令得到的日期时间型变量的值为“2000-1-1 23:33:34”，如果字段为空时返回0或空字符串或空字节集。可以通过“字段是否为空”命令确定"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_fetch_text(ret, args);
}
