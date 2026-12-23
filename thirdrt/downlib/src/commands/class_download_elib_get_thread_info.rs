//! 命令 30「取线程信息」 (GetThreadInfo)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取线程信息",
    eg: "GetThreadInfo",
    explain: "获得线程信息，通常用于多个对象使用相同的日志或交互回调函数时，在日志或交互回调函数中确定线程",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_GetThreadInfo",
    args: [
        edk::edk_arg!("线程信息数组", SDT_INT, ArgState::RECEIVE_VAR_ARRAY, "本参数是用于保存线程信息数组"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(30, ret, args) }
}
