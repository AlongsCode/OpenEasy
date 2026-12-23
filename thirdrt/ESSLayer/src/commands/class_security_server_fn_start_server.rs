//! 命令 1「启动」 (StartServer)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "启动",
    eg: "StartServer",
    explain: "启动保密服务器，绑定到指定端口，成功真，失败返回假。在启动之前必须设置相应的参数，否则启动失败",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "esslayer_fnStartServer",
    args: [
        edk::edk_arg!("端口号", SDT_INT, ArgState::NONE, "服务器的端口号"),
        edk::edk_arg!("处理函数", SDT_SUB_PTR, ArgState::NONE, "本参数作为服务程序的事件触发方法，如果有默认事件产生，系统将自动调用的该函数。例如客户端发送数据到服务程序，或者是有客户端连接到服务程序，或者有客户端主动或意外断开与服务程序的连接，系统都会自动执行该方法。该函数没有参数"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let port = crate::runtime::arg_i32(args, 1, -1);
    let cb = crate::runtime::arg_sub_ptr(args, 2);
    let ok = unsafe { crate::server::borrow_server_or_init(args) }
        .map(|s| s.start(port, cb))
        .unwrap_or(false);
    crate::runtime::write_bool(ret, ok);
}
