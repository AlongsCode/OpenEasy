//! 命令 9「取客户IP」 (GetClientIPAddr)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户IP",
    eg: "GetClientIPAddr",
    explain: "根据客户的句柄值取得客户的IP地址。成功取得客户的IP地址，返回真，如果客户已经不可用或其他意外情况发生，返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnGetClientIPAddr",
    args: [
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::NONE, "客户端的句柄值"),
        edk::edk_arg!("客户IP地址", SDT_TEXT, ArgState::RECEIVE_VAR, "客户端的IP地址。该参数作为方法“取客户IP”的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let handle = crate::runtime::arg_i32(args, 1, 0);
    let ip = unsafe {
        crate::server::borrow_server_or_init(args).and_then(|srv| srv.get_client_ip(handle))
    };
    let ok = match ip {
        Some(addr) => crate::runtime::write_byref_text_str(args, 2, &addr),
        None => false,
    };
    crate::runtime::write_bool(ret, ok);
}
