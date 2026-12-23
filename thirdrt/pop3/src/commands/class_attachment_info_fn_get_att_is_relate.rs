//! 命令 27「取是否嵌入式附件」 (GetIsRelate)
//! 所属数据类型: 1「附件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取是否嵌入式附件",
    eg: "GetIsRelate",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnGetAttIsRelate",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(27, ret, args) }
}
