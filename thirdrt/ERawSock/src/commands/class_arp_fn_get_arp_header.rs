//! 命令 19「取ARP头」 (GetArpHeader)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取ARP头",
    eg: "GetArpHeader",
    explain: "从指定的字节集中取得ARP头信息。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetArpHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("ARP头", local_type(6), ArgState::NONE, "待取得的ARP头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::arp_get_arp_header(args);
    crate::runtime::write_null(ret);
}
