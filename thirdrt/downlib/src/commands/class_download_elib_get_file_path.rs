//! 命令 32「取本地文件路径」 (GetFilePath)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取本地文件路径",
    eg: "GetFilePath",
    explain: "获得待下载文件保存在本地的路径。本命令在收到”存在同名文件“消息时使用可以获得已经存在的同名文件的路径。本命令在收到“下载上传开始”消息后使用可以获得当前下载的文件保存在本地的准确路径",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "downlib_elib_GetFilePath",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(32, ret, args) }
}
