//! 命令 9「断开连接」 (CloseClient)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "断开连接",
    eg: "CloseClient",
    explain: "断开指定客户端连接",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnCloseClient",
    args: [
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::NONE, "客户的句柄值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let client_handle = crate::runtime::arg_i32(args, 1, -1);
    let ok = unsafe { crate::server::borrow_server(args) }
        .map(|s| s.close_client(client_handle))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}
