//! 命令 8「析构」 (DestructorServer)
//! 所属数据类型: 0「邮槽服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "析构",
    eg: "DestructorServer",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnDestructorServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ServerClose, ret, args)
}
