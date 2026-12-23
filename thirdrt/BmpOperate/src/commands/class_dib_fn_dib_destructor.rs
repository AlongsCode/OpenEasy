//! 命令 1「析构函数」 (Desstructor)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "析构函数",
    eg: "Desstructor",
    explain: "“设备无关位图”类型的析构函数。隐藏",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "bmpoperate_fnDIBDestructor",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::destroy(ret, args);
}
