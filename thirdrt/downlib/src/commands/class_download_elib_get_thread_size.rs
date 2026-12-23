//! 命令 27「取任务数据」 (GetThreadSize)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取任务数据",
    eg: "GetThreadSize",
    explain: "获得任务数据，在指定的时间内执行本命令来取得任务数据。如果下载任务出现异常，可以通过“继续下载任务”来继续任务",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_GetThreadSize",
    args: [
        edk::edk_arg!("任务数据", SDT_BIN, ArgState::RECEIVE_VAR, "本参数是用于保存下载任务的相关数据的"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(27, ret, args) }
}
