//! 命令 23「客户端的析构函数」 (ReleaseClient)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "客户端的析构函数",
    eg: "ReleaseClient",
    explain: "如果客户端没有关闭的话，自动关闭",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnReleaseClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    crate::client::dtor_client(args);
}
