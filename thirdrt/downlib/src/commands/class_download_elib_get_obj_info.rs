//! 命令 29「取对象信息」 (GetObjInfo)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取对象信息",
    eg: "GetObjInfo",
    explain: "获得下载对象信息,通常用于多个对象使用相同的日志或交互回调函数时，在日志或交互回调函数中确定对象，如果失败返回-1",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetObjInfo",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(29, ret, args) }
}
