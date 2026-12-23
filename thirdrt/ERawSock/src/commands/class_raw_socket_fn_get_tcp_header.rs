//! 命令 8「取TCP报头」 (GetTCPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取TCP报头",
    eg: "GetTCPHeader",
    explain: "从指定的字节集中取得TCP报头信息。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetTCPHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("TCP报头", local_type(3), ArgState::NONE, "待取得的TCP报头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_get_tcp_header(args);
    crate::runtime::write_null(ret);
}
