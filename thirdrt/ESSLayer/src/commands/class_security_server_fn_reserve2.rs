//! 命令 12「备用」
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "备用",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnReserve2",
    fn: implement,
}

fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
    crate::runtime::write_bool(ret, false);
}
