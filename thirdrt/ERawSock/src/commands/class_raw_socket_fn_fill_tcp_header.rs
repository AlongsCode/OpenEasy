//! 命令 3「构造TCP报头」 (FillTCPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造TCP报头",
    eg: "FillTCPHeader",
    explain: "自行填充TCP报头数据。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnFillTCPHeader",
    args: [
        edk::edk_arg!("TCP报头", local_type(3)),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_fill_tcp_header(args);
    crate::runtime::write_null(ret);
}
