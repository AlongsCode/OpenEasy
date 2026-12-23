//! 命令 1「关闭」 (CloseSocket)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "关闭",
    eg: "CloseSocket",
    explain: "关闭原始套接字。成功返回真，失败返回假。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnCloseSocket",
    fn: implement,
}

fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
    let ok = crate::state::raw_close();
    crate::runtime::write_bool(ret, ok);
}
