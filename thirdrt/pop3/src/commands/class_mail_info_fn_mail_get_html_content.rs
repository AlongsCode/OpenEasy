//! 命令 26「取超文本内容」 (GetHTMLContent)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取超文本内容",
    eg: "GetHTMLContent",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "pop3_fnMailGetHTMLContent",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(26, ret, args) }
}
