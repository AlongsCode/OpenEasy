//! 命令 20「打开映射文件」 (OpenMapFile)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打开映射文件",
    eg: "OpenMapFile",
    explain: "打开一个其他进程创建的内存映射文件。执行成功返回真，否则返回假",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnOpenMapFile",
    args: [
        edk::edk_arg!("名称", SDT_TEXT, ArgState::NONE, "其他进程创建的内存映射文件名称"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapOpen, ret, args)
}
