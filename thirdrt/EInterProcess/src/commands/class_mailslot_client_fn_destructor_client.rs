//! 命令 13「析构」 (DestructorClient)
//! 所属数据类型: 1「邮槽客户机」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "析构",
    eg: "DestructorClient",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnDestructorClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ClientClose, ret, args)
}
