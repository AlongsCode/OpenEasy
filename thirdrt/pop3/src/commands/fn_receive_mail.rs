//! 命令 14「接收邮件」 (ReceiveMail)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "接收邮件",
    eg: "ReceiveMail",
    explain: "返回“邮件信息”数据类型。",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    symbol: "pop3_fnReceiveMail",
    args: [
        edk::edk_arg!("第几封", SDT_INT, ArgState::NONE, "表示接收第几封邮件。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(14, ret, args) }
}
