//! 命令 29「接收邮件序号」 (GetMailNo)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "接收邮件序号",
    eg: "GetMailNo",
    explain: "此序号对于每个服务器是唯一的，可用来比较邮件是否接收到本地。",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnGetMailNo",
    args: [
        edk::edk_arg!("第几封", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定是第几封邮件,如果此值为-1就表示获取每一封的序号。", -1),
        edk::edk_arg!("序号", SDT_TEXT, ArgState::RECEIVE_VAR_OR_ARRAY, "返回一封或多封邮件的序号。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(29, ret, args) }
}
