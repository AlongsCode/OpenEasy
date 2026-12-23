//! 命令 2「构造IP报头」 (FillIPHeader)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "构造IP报头",
    eg: "FillIPHeader",
    explain: "自行填充IP报头数据。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnFillIPHeader",
    args: [
        edk::edk_arg!("IP报头", local_type(2)),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::state::raw_fill_ip_header(args);
    crate::runtime::write_null(ret);
}
