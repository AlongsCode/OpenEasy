//! 命令 19「异步发送文本」 (SendAsynRequestText)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "异步发送文本",
    eg: "SendAsynRequestText",
    explain: "客户端发送异步请求文本到服务器。该方法执行成功返回真，执行失败返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnSendAsynRequestText",
    args: [
        edk::edk_arg!("请求信息", SDT_TEXT, ArgState::NONE, "客户端发送的请求信息的内容"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let req = crate::runtime::arg_text_bytes(args, 1);
    let ok = unsafe {
        crate::client::borrow_client_or_init(args)
            .map(|cli| cli.send_async(&req))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
