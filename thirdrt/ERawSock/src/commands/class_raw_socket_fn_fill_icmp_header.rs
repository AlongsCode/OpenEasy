//! 命令 4「构造ICMP报头」 (FillICMPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造ICMP报头",
    eg: "FillICMPHeader",
    explain: "自行填充ICMP报头数据。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnFillICMPHeader",
    args: [
        edk::edk_arg!("ICMP报头", local_type(4)),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_fill_icmp_header(args);
    crate::runtime::write_null(ret);
}
