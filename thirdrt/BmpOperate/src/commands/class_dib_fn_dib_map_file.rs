//! 命令 33「废弃_映射文件」 (MapFile)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "废弃_映射文件",
    eg: "MapFile",
    explain: "此 Windows 命令已废弃。保留原编号和参数签名。",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBMapFile",
    args: [
        edk::edk_arg!("位图文件名", SDT_TEXT),
        edk::edk_arg!("DC句柄", SDT_INT),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::deprecated(ret, args, false);
}
