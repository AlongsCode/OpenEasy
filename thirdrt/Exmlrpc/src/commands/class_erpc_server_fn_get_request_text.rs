//! 命令 4「取请求文本」 (GetRequestText)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取请求文本",
    eg: "GetRequestText",
    explain: "取得客户发出的请求信息文本。如果正确得到客户的请求信息，该方法返回真，否则返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnGetRequestText",
    args: [
        edk::edk_arg!("消息地址", SDT_INT, ArgState::NONE, "客户端发送过来的消息地址。“取请求文本”方法必须在用户定义的“处理函数”中调用，所以该值就是“处理函数”的参数值"),
        edk::edk_arg!("请求代码", SDT_TEXT, ArgState::RECEIVE_VAR, "服务器所接收的请求信息来源，该代码唯一标识客户端的一次请求，禁止修改它的值。该参数作为方法“取请求文本”的返回值"),
        edk::edk_arg!("请求信息", SDT_TEXT, ArgState::RECEIVE_VAR, "服务器所接收到的请求信息的详细内容。该参数作为方法“取请求文本”的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let token = crate::runtime::arg_i32(args, 1, 0);
    let ok = match crate::runtime::lookup_server_delivery(token) {
        Some(d) if d.msg_kind == 2 => {
            let ok1 = crate::runtime::write_byref_text_str(args, 2, &d.req_code);
            let ok2 = crate::runtime::write_byref_text_bytes(args, 3, &d.payload);
            ok1 && ok2
        }
        _ => false,
    };
    crate::runtime::write_bool(ret, ok);
}
