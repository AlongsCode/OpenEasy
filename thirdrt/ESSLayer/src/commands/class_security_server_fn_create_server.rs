//! 命令 0「服务器的构造函数」 (CreateServer)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "服务器的构造函数",
    eg: "CreateServer",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnCreateServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::server::init_server_slot(args);
    }
    crate::runtime::write_null(ret);
}
