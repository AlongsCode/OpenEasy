//! 命令 21「取返回文本」 (GetResultText)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取返回文本",
    eg: "GetResultText",
    explain: "在异步的请求方式下，取得服务器返回的结果。该方法必须在客户端的触发函数中调用。如果正确取得服务器的返回结果，该方法返回真，否则，该方法返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnGetResultText",
    args: [
        edk::edk_arg!("消息地址", SDT_INT, ArgState::NONE, "触发客户端处理函数的信息的地址。“取返回文本”方法必须在用户定义的“接收函数”中调用，所以该值就是“接收函数”的参数值"),
        edk::edk_arg!("结果信息", SDT_TEXT, ArgState::RECEIVE_VAR, "客户端得到的服务器返回的结果信息，该参数作为方法“取返回文本”的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let token = crate::runtime::arg_i32(args, 1, 0);
    let ok = match crate::runtime::lookup_client_delivery(token) {
        Some(d) if d.msg_kind == 1 => crate::runtime::write_byref_text_bytes(args, 2, &d.payload),
        _ => false,
    };
    crate::runtime::write_bool(ret, ok);
}
