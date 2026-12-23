//! 命令 10「服务析构函数」 (ServerRelease)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "服务析构函数",
    eg: "ServerRelease",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnReleaseServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::server::release_server_slot(args);
    }
    crate::runtime::write_null(ret);
}
