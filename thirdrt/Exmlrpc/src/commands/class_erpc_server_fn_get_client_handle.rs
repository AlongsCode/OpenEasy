//! 命令 8「取客户句柄」 (GetClientHandle)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户句柄",
    eg: "GetClientHandle",
    explain: "根据客户的请求信息地址取得客户的句柄。成功取得客户句柄，返回真，如果客户已经不可用或其他意外情况发生，返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnGetClientHandle",
    args: [
        edk::edk_arg!("消息地址", SDT_INT, ArgState::NONE, "客户端发送过来的消息地址。“取客户句柄”方法必须在用户定义的“处理函数”中调用，所以该值就是“处理函数”的参数值"),
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::RECEIVE_VAR, "服务器所接收到的信息来源的客户句柄。该参数作为方法“取客户句柄”的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let token = crate::runtime::arg_i32(args, 1, 0);
    let ok = match crate::runtime::lookup_server_delivery(token) {
        Some(d) => crate::runtime::write_byref_i32(args, 2, d.client_handle),
        None => false,
    };
    crate::runtime::write_bool(ret, ok);
}
