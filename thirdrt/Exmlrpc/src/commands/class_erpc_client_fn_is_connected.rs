//! 命令 30「是否已连接」 (IsConnected)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "是否已连接",
    eg: "IsConnected",
    explain: "返回当前客户端与服务器的连接是否仍然处于活跃状态",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnClientIsConnected",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let connected = unsafe {
        crate::client::borrow_client_or_init(args)
            .map(|cli| cli.is_connected())
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, connected);
}
