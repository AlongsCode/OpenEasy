//! 命令 17「取IP报头」 (GetArpIPHeader)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取IP报头",
    eg: "GetArpIPHeader",
    explain: "从指定的字节集中取得IP报头信息。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetArpIPHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("IP报头", local_type(2), ArgState::NONE, "待取得的IP报头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::arp_get_ip_header(args);
    crate::runtime::write_null(ret);
}
