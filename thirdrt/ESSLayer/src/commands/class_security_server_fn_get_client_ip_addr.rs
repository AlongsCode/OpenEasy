//! 命令 7「取客户IP」 (GetClientIPAddr)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户IP",
    eg: "GetClientIPAddr",
    explain: "取客户端IP地址，成功返回客户端IP和端口的文本形式（形如“192.168.0.8:1234”），失败返回空字符串。注意：在连接已经断开的情况下，只有在服务程序的“处理函数”中第一时间（即收到断开通知时）调用本方法，才能获取用户IP；而且，由于连接已经断开，该IP已没有实际意义，仅用于标识。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "esslayer_fnGetClientIPAddr",
    args: [
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::NONE, "客户的句柄值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let client_handle = crate::runtime::arg_i32(args, 1, -1);
    let ip = unsafe { crate::server::borrow_server(args) }
        .map(|s| s.get_client_ip(client_handle))
        .unwrap_or_default();
    crate::runtime::write_text(ret, &ip);
}
