//! 命令 6「发送」 (sendto)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "发送",
    eg: "sendto",
    explain: "向指定的位置发送原始套接字数据报。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnsendto",
    args: [
        edk::edk_arg!("对方IP", SDT_TEXT, ArgState::NONE, "接收方的IP信息。"),
        edk::edk_arg!("对方端口", SDT_INT, ArgState::OPTIONAL, "接收方的端口信息。"),
        edk::edk_arg!("等待时间", SDT_INT, ArgState::OPTIONAL, "等待发送的时间范围。单位为毫秒。"),
        edk::edk_arg!("数据", SDT_ALL, ArgState::OPTIONAL, "准备发送的数据。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = crate::state::raw_sendto(args);
    crate::runtime::write_bool(ret, ok);
}
