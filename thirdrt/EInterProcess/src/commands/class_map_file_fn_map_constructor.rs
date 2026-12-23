//! 命令 17「映射文件构造」 (MapConstructor)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "映射文件构造",
    eg: "MapConstructor",
    owner_type: 2,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnMapConstructor",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapInit, ret, args)
}
