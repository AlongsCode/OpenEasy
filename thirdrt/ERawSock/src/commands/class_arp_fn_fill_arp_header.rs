//! 命令 14「构造ARP头」 (FillArpHeader)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造ARP头",
    eg: "FillArpHeader",
    explain: "自行填充ARP头数据。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnFillArpHeader",
    args: [
        edk::edk_arg!("ARP头", local_type(6)),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::arp_fill_arp_header(args);
    crate::runtime::write_null(ret);
}
