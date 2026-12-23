//! 命令 47「字段是否为空」 (field_is_null)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "字段是否为空",
    eg: "field_is_null",
    explain: "判断记录集中当前行的某个字段是否为空，不为空返回真，为空返回假",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "mysql_elib_mysql_field_is_null",
    args: [
        edk::edk_arg!("记录集句柄", SDT_PTR, ArgState::NONE, "本参数必须是本进程调用“取记录集”命令得到的返回值"),
        edk::edk_arg!("字段", SDT_ALL, ArgState::NONE, "本参数指定您想要读取的字段，可以是字段名称或是字段序号"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_field_is_null(ret, args);
}
