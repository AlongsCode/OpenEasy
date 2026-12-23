//! 命令 14「客户端的构造函数」 (CreateClient)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "客户端的构造函数",
    eg: "CreateClient",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnCreateClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    crate::client::ctor_client(args);
}
