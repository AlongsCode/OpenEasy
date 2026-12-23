//! 命令 26「废弃_创建兼容位图」 (CreateCompitableBitmap)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "废弃_创建兼容位图",
    eg: "CreateCompitableBitmap",
    explain: "此 Windows 命令已废弃。保留原编号和参数签名。",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBCreateCompitableBitmap",
    args: [
        edk::edk_arg!("窗口句柄", SDT_INT, ArgState::OPTIONAL, "所创建出来的位图将和该窗口的设备环境（DC）兼容。如果本参数省略，默认使用桌面窗口句柄"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::deprecated(ret, args, 0i32);
}
