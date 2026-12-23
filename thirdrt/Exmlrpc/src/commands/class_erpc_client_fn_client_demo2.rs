//! 命令 25「备用」
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "备用",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnClientDemo2",
    fn: implement,
}

fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
    crate::runtime::write_bool(ret, true);
}
