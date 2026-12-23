//! 命令 22「读数据」 (ReadMapFile)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "读数据",
    eg: "ReadMapFile",
    explain: "从已经创建或打开的内存映射文件中读出数据，成功返回真，失败返回假。读写不得超出当前映射范围",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnReadMapFileData",
    args: [
        edk::edk_arg!("起始位置", SDT_INT64, ArgState::NONE, "从已经映射到内存的内存映射文件中读出的数据的起始位置。起始位置的值从0开始"),
        edk::edk_arg!("长度", SDT_INT, ArgState::NONE, "从已经映射到内存的内存映射文件中读出的数据的长度"),
        edk::edk_arg!("数据", SDT_BIN, ArgState::RECEIVE_VAR, "从内存映射文件中读出的数据，作为方法的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapRead, ret, args)
}
