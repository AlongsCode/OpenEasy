//! 命令 9「取ICMP报头」 (GetICMPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取ICMP报头",
    eg: "GetICMPHeader",
    explain: "从指定的字节集中取得ICMP报头信息。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetICMPHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("ICMP报头", local_type(4), ArgState::NONE, "待取得的ICMP报头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_get_icmp_header(args);
    crate::runtime::write_null(ret);
}
