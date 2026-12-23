//! 命令 16「关闭」 (CloseMailslotClient)
//! 所属数据类型: 1「邮槽客户机」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "关闭",
    eg: "CloseMailslotClient",
    explain: "关闭已经创建的邮槽客户机",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCloseMailslotClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ClientClose, ret, args)
}
