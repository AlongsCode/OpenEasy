//! 命令 45「取重试数」 (GetUpDataTautologyCount)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取重试数",
    eg: "GetUpDataTautologyCount",
    explain: "获得重试次数",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetUpDataTautologyCount",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(45, ret, args) }
}
