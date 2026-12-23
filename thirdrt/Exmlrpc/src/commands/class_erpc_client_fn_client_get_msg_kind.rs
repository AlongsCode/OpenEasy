//! 命令 24「取消息类型」 (ClientGetMsgKind)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取消息类型",
    eg: "ClientGetMsgKind",
    explain: "取得触发客户端处理函数的消息类型。该方法必须在客户端的触发函数中调用。如果服务器关闭或者与客户的连接意外断开返回0，如果客户端接收到数据返回1，出错返回-1",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnClientGetMsgKind",
    args: [
        edk::edk_arg!("消息地址", SDT_INT, ArgState::NONE, "触发客户端处理函数的消息地址"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let token = crate::runtime::arg_i32(args, 1, 0);
    let kind = crate::runtime::lookup_client_delivery(token)
        .map(|d| d.msg_kind)
        .unwrap_or(-1);
    crate::runtime::write_i32(ret, kind);
}
