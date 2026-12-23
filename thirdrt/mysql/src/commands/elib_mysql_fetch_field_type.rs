//! 命令 22「取字段属性」 (field_type)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取字段属性",
    eg: "field_type",
    explain: "取得字段的属性，返回与字段类型常量向对应的值，出错返回-1",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "mysql_elib_mysql_fetch_field_type",
    args: [
        edk::edk_arg!("记录集句柄", SDT_PTR, ArgState::NONE, "本参数必须是本进程调用“取记录集”命令得到的返回值"),
        edk::edk_arg!("字段名或字段序号", SDT_ALL, ArgState::NONE, "本参数是您要取得属性的字段的名称或序号"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::raw_fetch_field_type(ret, args);
}
