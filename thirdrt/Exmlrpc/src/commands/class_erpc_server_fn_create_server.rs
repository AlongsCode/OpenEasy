//! 命令 0「服务器的构造函数」 (CreateServer)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "服务器的构造函数",
    eg: "CreateServer",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnCreateServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    crate::server::ctor_server(args);
}
