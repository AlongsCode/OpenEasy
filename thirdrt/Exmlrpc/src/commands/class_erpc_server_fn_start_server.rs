//! 命令 1「启动」 (StartServer)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "启动",
    eg: "StartServer",
    explain: "启动服务程序。服务启动后，就可以接收客户端发出的信息，并且可以向客户端发送回复信息。该方法执行成功返回真，执行失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnStartServer",
    args: [
        edk::edk_arg!("端口号", SDT_INT, ArgState::NONE, "本参数作为服务启动的端口号（填 0 表示由系统自动分配可用端口）"),
        edk::edk_arg!("处理函数", SDT_SUB_PTR, ArgState::OPTIONAL, "可选：传统消息回调函数指针。使用声明式 @eRPC方法 / @eRPC事件 时可省略本参数"),
        edk::edk_arg!("采用串行处理方式", SDT_BOOL, ArgState::OPTIONAL, "可选：传统回调是否串行处理。提供处理函数时默认真，声明式模式默认假"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let port = crate::runtime::arg_i32(args, 1, 0);
    let cb = crate::runtime::arg_sub_ptr(args, 2);
    let serial = crate::runtime::arg_bool(args, 3, cb != 0);
    let ok = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.start(port, cb, serial))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
