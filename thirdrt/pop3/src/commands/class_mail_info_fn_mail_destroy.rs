//! 命令 2「析构函数」 (~MailInfo)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "析构函数",
    eg: "~MailInfo",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "pop3_fnMailDestroy",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(2, ret, args) }
}
