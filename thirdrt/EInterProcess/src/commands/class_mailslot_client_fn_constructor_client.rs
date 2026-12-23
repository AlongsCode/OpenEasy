//! 命令 12「创建」 (ConstructorClient)
//! 所属数据类型: 1「邮槽客户机」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "ConstructorClient",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnConstructorClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ClientInit, ret, args)
}
