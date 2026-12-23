//! 命令 7「取IP报头」 (GetIPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取IP报头",
    eg: "GetIPHeader",
    explain: "从指定的字节集中取得IP报头信息。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnGetIPHeader",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::NONE, "待取得报头信息的数据。"),
        edk::edk_arg!("IP报头", local_type(2), ArgState::NONE, "待取得的IP报头。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_get_ip_header(args);
    crate::runtime::write_null(ret);
}
