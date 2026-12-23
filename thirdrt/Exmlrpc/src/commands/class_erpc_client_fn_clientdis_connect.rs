//! 命令 16「断开」 (ClientdisConnect)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "断开",
    eg: "ClientdisConnect",
    explain: "切断与服务器的连接",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnClientdisConnect",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    unsafe {
        if let Some(cli) = crate::client::borrow_client_or_init(args) {
            cli.disconnect();
        }
    }
}
