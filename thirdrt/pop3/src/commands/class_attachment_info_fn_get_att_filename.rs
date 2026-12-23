//! 命令 18「取文件名」 (GetAttFilename)
//! 所属数据类型: 1「附件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取文件名",
    eg: "GetAttFilename",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "pop3_fnGetAttFilename",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(18, ret, args) }
}
