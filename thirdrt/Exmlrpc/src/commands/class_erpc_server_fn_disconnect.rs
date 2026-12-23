//! 命令 12「断开连接」 (Disconnect)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "断开连接",
    eg: "Disconnect",
    explain: "断开与一个客户的连接",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnDisconnect",
    args: [
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::NONE, "欲断开的客户端的句柄"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    let handle = crate::runtime::arg_i32(args, 1, 0);
    unsafe {
        if let Some(srv) = crate::server::borrow_server_or_init(args) {
            let _ = srv.disconnect_client(handle);
        }
    }
}
