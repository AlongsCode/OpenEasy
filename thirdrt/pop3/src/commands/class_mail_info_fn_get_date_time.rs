//! 命令 5「取日期」 (GetDate)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取日期",
    eg: "GetDate",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_DATE_TIME,
    symbol: "pop3_fnGetDateTime",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(5, ret, args) }
}
