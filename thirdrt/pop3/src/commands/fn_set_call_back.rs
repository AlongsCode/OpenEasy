//! 命令 31「注册邮件接收回调函数」 (SetMailRecvCallBack)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "注册邮件接收回调函数",
    eg: "SetMailRecvCallBack",
    explain: "注册一个回调函数，主要用于接收邮件时的进度显示。注：此回调函数中不要进行耗时的操作，否则邮件服务器会断开!不要调用邮件接收支持库中和服务器交互的命令，否则可能出现死循环!",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnSetCallBack",
    args: [
        edk::edk_arg!("函数地址", SDT_SUB_PTR, ArgState::NONE, "本参数表示函数的地址，是易语言定义的子程序的地址。为0表示取消注册的回调函数。子程序的参数第一个为“整数型”表示接收邮件命令类型值，是“命令类型”数据类型中的常量值；参数第二个为“整数型”表示接收第几封邮件；参数第三个为“整数型”表示本次接收到的数据量单位为字节。子程序返回值为逻辑型。返回真表示继续接收此邮件，返回假表示不接收此邮件。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(31, ret, args) }
}
