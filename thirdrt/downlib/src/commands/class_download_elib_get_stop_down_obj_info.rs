//! 命令 31「取任务数据项」 (GetStopDownObjInfo)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取任务数据项",
    eg: "GetStopDownObjInfo",
    explain: "获得通过“停止指定任务”命令返回的任务信息中的各类数据。失败返回-1",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetStopDownObjInfo",
    args: [
        edk::edk_arg!("任务数据", SDT_BIN, ArgState::NONE, "本参数是通过“停止任务”命令所获得的任务数据"),
        edk::edk_arg!("数据类型", SDT_INT, ArgState::NONE, "需要获得的任务信息的类型。如果”类型参数“作为指定具体断点序号使用，那么它从1开始不大于断点个数,1 待下载文件总长度，2 已下载总长度,3 断点个数,4 指定断点开始下载位置,类型参数为序号,5 指定断点待下载长度,类型参数为序号,6 指定断点已下载长度,类型参数为序号"),
        edk::edk_arg!("类型参数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "根据”数据类型“参数的不同而不同。当需要查询的信息类型没有指定本参数的意义时，本参数无意义"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(31, ret, args) }
}
