//! 命令 0「构造函数」 (Constructor)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造函数",
    eg: "Constructor",
    explain: "“设备无关位图”类型的构造函数。隐藏",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_CONSTRUCT.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "bmpoperate_fnDIBConstructor",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::construct(ret, args);
}
