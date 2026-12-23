//! 命令 6「取大小」 (GetSize)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取大小",
    eg: "GetSize",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "pop3_fnGetSize",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(6, ret, args) }
}
