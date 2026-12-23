//! 命令 44「取已上传长」 (GetUpDataSize)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取已上传长",
    eg: "GetUpDataSize",
    explain: "获得任务已上传大小",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetUpDataSize",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(44, ret, args) }
}
