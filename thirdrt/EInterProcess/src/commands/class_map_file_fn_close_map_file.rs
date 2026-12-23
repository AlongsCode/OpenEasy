//! 命令 25「关闭映射文件」 (CloseMapFile)
//! 所属数据类型: 2「内存映射文件」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "关闭映射文件",
    eg: "CloseMapFile",
    explain: "关闭已经创建或打开的内存映射文件",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "einterprocess_fnCloseMapFile",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::bridge::invoke(crate::bridge::Member::MapClose, ret, args)
}
