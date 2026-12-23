//! 命令 20「取数据」 (GetAttData)
//! 所属数据类型: 1「附件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取数据",
    eg: "GetAttData",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BIN,
    symbol: "pop3_fnGetAttData",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(20, ret, args) }
}
