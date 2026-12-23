//! 命令 10「打开网络适配器」 (OpenAdapter)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打开网络适配器",
    eg: "OpenAdapter",
    explain: "打开指定的网络适配器。成功返回真；失败返回假。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnOpenAdapter",
    args: [
        edk::edk_arg!("网卡序号", SDT_INT, ArgState::OPTIONAL, "要打开的网卡序号。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = crate::state::arp_open_adapter(args);
    crate::runtime::write_bool(ret, ok);
}
