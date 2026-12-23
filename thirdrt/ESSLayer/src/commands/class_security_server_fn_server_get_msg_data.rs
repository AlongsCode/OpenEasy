//! 命令 8「取回数据」 (ServerGetMsgData)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取回数据",
    eg: "ServerGetMsgData",
    explain: "取得到达服务程序的数据。该方法必须在服务程序的“处理函数”中使用。使用本方法之前首先应该通过“取消息代码”方法得到消息的代码，如果消息代码等于3再调用本方法得到客户端发送到服务器的数据。如果成功取回数据返回真，否则返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnServerGetMsgData",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::RECEIVE_VAR, "客户端发送到服务器的数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = unsafe { crate::server::borrow_server(args) }
        .and_then(|s| s.get_msg_data())
        .map(|data| crate::runtime::write_byref_bin(args, 1, &data))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}
