//! 命令 17「同步发送文本」 (SendSynRequestText)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "同步发送文本",
    eg: "SendSynRequestText",
    explain: "在客户端发送同步请求文本到服务器，当收到服务器返回的结果后，该方法才返回，否则为阻塞状态直到超时。如果该方法正确执行并接收到服务器返回的结果，该方法返回1。如果在超时时间内没能接收到服务器的返回结果，该方法返回0。如果出现其他错误没能接收到服务器的返回结果，该方法返回-1",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnSendSynRequestText",
    args: [
        edk::edk_arg!("请求文本", SDT_TEXT, ArgState::NONE, "客户端发送的请求文本的内容"),
        edk::edk_arg!("结果文本", SDT_TEXT, ArgState::RECEIVE_VAR, "服务器返回的结果内容"),
        edk::edk_arg!("超时", SDT_INT, ArgState::NONE, "同步机制下“发送请求”方法的最大允许等待时间。单位为毫秒。该值必须大于等于0"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let req = crate::runtime::arg_text_bytes(args, 1);
    let timeout_ms = crate::runtime::arg_i32(args, 3, 30_000);
    let (st, reply) = unsafe {
        crate::client::borrow_client_or_init(args)
            .map(|cli| cli.send_sync(&req, timeout_ms))
            .unwrap_or((-1, None))
    };
    let final_status = match reply {
        Some(data) if st == 1 => {
            if crate::runtime::write_byref_text_bytes(args, 2, &data) {
                1
            } else {
                -1
            }
        }
        _ => st,
    };
    crate::runtime::write_i32(ret, final_status);
}
