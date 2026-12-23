//! 命令 13「获取邮件大小」 (GetMailSize)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "获取邮件大小",
    eg: "GetMailSize",
    explain: "获取每一封邮件的大小。",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnGetOneMailSize",
    args: [
        edk::edk_arg!("第几封", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定是第几封邮件,如果此值为-1就表示获取每一封的大小。", -1),
        edk::edk_arg!("大小", SDT_INT, ArgState::RECEIVE_VAR_OR_ARRAY, "返回一封或多封邮件的大小。如果为此参数提供数组变量，而参数“第几封”不为-1，则指定邮件的大小将写入数组第一个成员中。"),
        edk::edk_arg!("总数", SDT_INT, ArgState::OPTIONAL, "本参数在“第几封”为-1时有效,为“获取邮件信息”方法返回的邮件总数。如果被省略，则自动获取邮件总数。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(13, ret, args) }
}
