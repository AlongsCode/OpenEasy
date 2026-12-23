//! 命令 13「构造以太网头」 (FillEthHeader)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造以太网头",
    eg: "FillEthHeader",
    explain: "自行填充以太网头数据。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnFillEthHeader",
    args: [
        edk::edk_arg!("以太网头", local_type(5), ArgState::NONE, "待取得的以太网头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::arp_fill_eth_header(args);
    crate::runtime::write_null(ret);
}
