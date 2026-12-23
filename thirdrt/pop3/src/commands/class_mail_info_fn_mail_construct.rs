//! 命令 0「构造函数」 (MailInfo)
//! 所属数据类型: 0「邮件信息」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造函数",
    eg: "MailInfo",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "pop3_fnMailConstruct",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(0, ret, args) }
}
