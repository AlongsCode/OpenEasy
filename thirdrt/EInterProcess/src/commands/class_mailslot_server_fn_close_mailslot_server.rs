//! 命令 11「关闭」 (CloseMailslotServer)
//! 所属数据类型: 0「邮槽服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "关闭",
    eg: "CloseMailslotServer",
    explain: "关闭邮槽服务器",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCloseMailslotServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ServerClose, ret, args)
}
