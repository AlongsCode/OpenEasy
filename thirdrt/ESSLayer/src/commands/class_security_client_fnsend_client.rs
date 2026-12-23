//! 命令 21「发送数据」 (send_client)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "发送数据",
    eg: "send_client",
    explain: "向指定服务器发送数据",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnsend_client",
    args: [
        edk::edk_arg!("数据", SDT_ALL, ArgState::NONE, "准备发送的数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = match (
        unsafe { crate::client::borrow_client(args) },
        crate::runtime::arg_send_payload(args, 1),
    ) {
        (Some(c), Some(payload)) => c.send_data(payload),
        _ => false,
    };
    crate::runtime::write_bool(ret, ok);
}
