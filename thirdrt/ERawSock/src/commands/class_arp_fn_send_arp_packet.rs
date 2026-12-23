//! 命令 15「发送」 (SendArpPacket)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "发送",
    eg: "SendArpPacket",
    explain: "发送指定的ARP包。成功返回真；失败返回假。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnSendArpPacket",
    args: [
        edk::edk_arg!("发送次数", SDT_INT, ArgState::OPTIONAL, "在发送一个ARP包时，重复发送的次数。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = crate::state::arp_send_packet(args);
    crate::runtime::write_bool(ret, ok);
}
