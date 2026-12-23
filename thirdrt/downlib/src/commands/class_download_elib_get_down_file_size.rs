//! 命令 26「取已下载长」 (GetDownFileSize)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取已下载长",
    eg: "GetDownFileSize",
    explain: "获得任务已下载大小",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetDownFileSize",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(26, ret, args) }
}
