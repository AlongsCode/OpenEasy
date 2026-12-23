//! 命令 4「发送数据」 (ServerSendData)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "发送数据",
    eg: "ServerSendData",
    explain: "向指定客户端发送数据，该方法执行成功返回真，失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnServerSendData",
    args: [
        edk::edk_arg!("客户端句柄", SDT_INT, ArgState::NONE, "欲发送到客户端的句柄"),
        edk::edk_arg!("数据", SDT_ALL, ArgState::NONE, "准备发送的数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let client_handle = crate::runtime::arg_i32(args, 1, -1);
    let ok = match (
        unsafe { crate::server::borrow_server(args) },
        crate::runtime::arg_send_payload(args, 2),
    ) {
        (Some(s), Some(payload)) => s.send_data(client_handle, payload),
        _ => false,
    };
    crate::runtime::write_bool(ret, ok);
}
