//! 命令 39「下载对象析构函数」 (DownFreeCmd)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "下载对象析构函数",
    eg: "DownFreeCmd",
    explain: "下载对象析构函数",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "downlib_elib_DownFreeCmd",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(39, ret, args) }
}
