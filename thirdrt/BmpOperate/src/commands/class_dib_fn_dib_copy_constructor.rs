//! 命令 2「复制构造函数」 (CopyConstructor)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "复制构造函数",
    eg: "CopyConstructor",
    explain: "“设备无关位图”类型的复制构造函数。隐藏",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_COPY.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "bmpoperate_fnDIBCopyConstructor",
    args: [
        edk::edk_arg!("源对象", local_type(0)),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::copy(ret, args);
}
