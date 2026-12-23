//! 命令 24「解除映射」 (UnMapToMemory)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "解除映射",
    eg: "UnMapToMemory",
    explain: "“映射到内存”方法的反操作，将已经映射到内存的文件解除映射",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnUnMapToMemory",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapUnview, ret, args)
}
