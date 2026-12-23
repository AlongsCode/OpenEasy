//! 命令 20「取回数据」 (recv_client)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取回数据",
    eg: "recv_client",
    explain: "取回服务程序发送到客户端的数据。该方法必须在客户程序的“处理函数”中使用。使用本方法之前首先应该通过“取消息代码”方法得到消息的代码，如果消息代码等于2再调用本方法得到服务程序发送到客户端的数据。如果成功取回数据返回真，否则返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnrecv_client",
    args: [
        edk::edk_arg!("数据", SDT_BIN, ArgState::RECEIVE_VAR, "服务器发送到客户端的数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = unsafe { crate::client::borrow_client(args) }
        .and_then(|c| c.get_msg_data())
        .map(|data| crate::runtime::write_byref_bin(args, 1, &data))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}
