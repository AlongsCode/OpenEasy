//! 命令 27「废弃_从句柄创建」 (FromHandle)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "废弃_从句柄创建",
    eg: "FromHandle",
    explain: "此 Windows 命令已废弃。保留原编号和参数签名。",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBFromHandle",
    args: [
        edk::edk_arg!("位图句柄", SDT_INT, ArgState::NONE, "一个位图句柄（HBITMAP）"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::deprecated(ret, args, false);
}
