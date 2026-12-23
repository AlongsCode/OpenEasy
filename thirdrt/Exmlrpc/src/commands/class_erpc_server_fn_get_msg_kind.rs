//! 命令 27「取消息类型」 (GetMsgKind)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取消息类型",
    eg: "GetMsgKind",
    explain: "取得触发服务端处理函数的消息类型。有客户连接到服务端返回0，有客户主动或意外断开与服务端的连接返回1，客户端发送字节流到服务器返回2，出错返回-1",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnGetMsgKind",
    args: [
        edk::edk_arg!("消息地址", SDT_INT, ArgState::NONE, "触发服务器端处理函数的消息地址"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let token = crate::runtime::arg_i32(args, 1, 0);
    let kind = crate::runtime::lookup_server_delivery(token)
        .map(|d| d.msg_kind)
        .unwrap_or(-1);
    crate::runtime::write_i32(ret, kind);
}
