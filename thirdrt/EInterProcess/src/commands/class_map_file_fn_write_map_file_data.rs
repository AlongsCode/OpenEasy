//! 命令 23「写数据」 (WriteMapFile)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "写数据",
    eg: "WriteMapFile",
    explain: "向已经创建或打开的内存映射文件中写入数据，成功写入返回真，失败返回假。读写不得超出当前映射范围",
    owner_type: 2,
    ret: SDT_BOOL,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnWriteMapFileData",
    args: [
        edk::edk_arg!("起始位置", SDT_INT64, ArgState::NONE, "向内存映射文件中写入的数据的起始位置。起始位置的值从0开始"),
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "欲写入的数据。注意写数据时，数据的长度不能超过映射文件的边界"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapWrite, ret, args)
}
