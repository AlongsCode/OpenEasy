//! 命令 10「连接收信服务器」 (ConnectPop3Server)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "连接收信服务器",
    eg: "ConnectPop3Server",
    explain: "连接到指定的POP3邮件接收服务器，成功返回真，失败返回假",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnConnectServer",
    args: [
        edk::edk_arg!("收信邮件服务器地址", SDT_TEXT, ArgState::NONE, "指定用作接收邮件的POP3邮件服务器地址。"),
        edk::edk_arg!("端口号", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定欲连接到POP3邮件服务器上的端口号，如果本参数被省略，默认值为标准 110 端口。", 110),
        edk::edk_arg!("用户名", SDT_TEXT, ArgState::NONE, "指定在POP3邮件服务器上的用户帐号名称。"),
        edk::edk_arg!("密码", SDT_TEXT, ArgState::NONE, "指定在POP3邮件服务器上的用户帐号密码。"),
        edk::edk_arg!("最长等待时间", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定在收信过程中等待POP3邮件服务器响应的最大时间，单位为毫秒。", 30000),
        edk::edk_arg!("重试次数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "指定在验证阶段，如果某一项(如：用户名或口令)验证失败后重试的次数。如果本参数被省略，默认值为 3 次。", 3),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(10, ret, args) }
}
