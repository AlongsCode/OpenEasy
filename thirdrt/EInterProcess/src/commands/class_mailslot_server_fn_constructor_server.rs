//! 命令 7「创建」 (ConstructorServer)
//! 所属数据类型: 0「邮槽服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "ConstructorServer",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnConstructorServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::ServerInit, ret, args)
}
