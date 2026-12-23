//! 命令 32「设置代理服务器」 (SetProxyServer)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "设置代理服务器",
    eg: "SetProxyServer",
    explain: "设置代理服务器信息。注：此方法要在“连接收信服务器”命令之前调用。",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "pop3_fnSetProxyServer",
    args: [
        edk::edk_arg!("类型", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "表示代理服务器的类型，0：不用代理，1：HTTP1.1代理，2：SOCKS5代理。"),
        edk::edk_arg!("地址", SDT_TEXT, ArgState::NONE, "表示代理服务器的IP地址。"),
        edk::edk_arg!("端口", SDT_INT, ArgState::NONE, "表示代理服务器的端口。"),
        edk::edk_arg!("用户名", SDT_TEXT, ArgState::NONE, "表示代理服务器需要验证的用户名。"),
        edk::edk_arg!("口令", SDT_TEXT, ArgState::NONE, "表示代理服务器需要验证的口令。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::dispatch(32, ret, args) }
}
