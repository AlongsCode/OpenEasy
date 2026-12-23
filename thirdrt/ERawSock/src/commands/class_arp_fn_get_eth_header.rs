//! 命令 18「取以太网头」 (GetEthHeader)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取以太网头",
    eg: "GetEthHeader",
    explain: "从指定的字节集中取得以太网头信息。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetEthHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("以太网头", local_type(5), ArgState::NONE, "待取得的以太网头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::arp_get_eth_header(args);
    crate::runtime::write_null(ret);
}
