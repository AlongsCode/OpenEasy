//! 命令 19「取编码方式」 (GetAttEncode)
//! 所属数据类型: 1「附件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取编码方式",
    eg: "GetAttEncode",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "pop3_fnGetAttEncode",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(19, ret, args) }
}
