//! 命令 7「发送字节集」 (SendBinary)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "发送字节集",
    eg: "SendBinary",
    explain: "服务程序发送字节集数据到客户端。该方法执行成功返回真，失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnSendResultBin",
    args: [
        edk::edk_arg!("目的端", SDT_ALL, ArgState::NONE, "该参数可以接受两种不同的数据，一个是“请求代码”，一个是“客户句柄”，这两种数据都可以作为服务程序发送数据的目的端，当参数为“请求代码”时，发送的目的端就是该请求代码的来源"),
        edk::edk_arg!("发送信息", SDT_BIN, ArgState::NONE, "服务器所要发送的字节集形式的结果信息"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let payload = crate::runtime::arg_bin_bytes(args, 2);
    let ok = match crate::runtime::arg_send_target(args, 1) {
        Some(crate::runtime::SendTarget::RequestCode(code)) => unsafe {
            crate::server::borrow_server_or_init(args)
                .map(|srv| srv.send_to_request_code(&code, &payload))
                .unwrap_or(false)
        },
        Some(crate::runtime::SendTarget::ClientHandle(handle)) => unsafe {
            crate::server::borrow_server_or_init(args)
                .map(|srv| srv.send_to_client_handle(handle, &payload))
                .unwrap_or(false)
        },
        None => false,
    };
    crate::runtime::write_bool(ret, ok);
}
