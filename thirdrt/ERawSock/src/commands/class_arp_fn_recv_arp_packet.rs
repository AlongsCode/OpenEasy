//! 命令 16「接收」 (RecvArpPacket)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "接收",
    eg: "RecvArpPacket",
    explain: "接收所有通过的数据包。出错返回空字节集。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BIN,
    symbol: "erawsock_fnRecvArpPacket",
    fn: implement,
}

fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
    let data = crate::state::arp_recv_packet();
    crate::runtime::write_bin(ret, &data);
}
