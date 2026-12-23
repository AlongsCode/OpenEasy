//! 命令 30「接收邮件前几行」 (GetMailTop)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "接收邮件前几行",
    eg: "GetMailTop",
    explain: "从服务器上获取邮件前几行的内容。",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    symbol: "pop3_fnGetMailTop",
    args: [
        edk::edk_arg!("第几封", SDT_INT, ArgState::NONE, "指定是第几封邮件。"),
        edk::edk_arg!("共几行", SDT_INT, ArgState::NONE, "指定要获取邮件的前几行内容。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(30, ret, args) }
}
