//! 命令 15「连接」 (ClientConnect)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "连接",
    eg: "ClientConnect",
    explain: "连接到指定地址和端口号的服务器。连接成功返回真，连接失败返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnClientConnect",
    args: [
        edk::edk_arg!("端口号", SDT_INT, ArgState::NONE, "本参数作为欲连接的服务器的端口号，该值的取值范围在0到65535之间"),
        edk::edk_arg!("服务器地址", SDT_TEXT, ArgState::NONE, "本参数是欲连接的服务器的IP地址，也可以是服务器的域名或者是内网的计算机名"),
        edk::edk_arg!("请求方式", SDT_BOOL, ArgState::OPTIONAL, "可选：真=同步/协程请求方式（默认），假=传统异步回调方式"),
        edk::edk_arg!("处理函数", SDT_SUB_PTR, ArgState::OPTIONAL, "同步请求的方式下，该参数没有意义可以省略。异步请求模式下如果客户端接收到数据或者与服务器的连接被断开，该函数就会被系统调用。该函数有一个整形的参数，该参数代表触发该处理函数的消息地址，客户端可以通过该地址得到消息的类型和内容"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let port = crate::runtime::arg_i32(args, 1, 0);
    let host = crate::runtime::arg_text_lossy(args, 2);
    let sync_mode = crate::runtime::arg_bool(args, 3, true);
    let cb = crate::runtime::arg_sub_ptr(args, 4);
    let ok = unsafe {
        crate::client::borrow_client_or_init(args)
            .map(|cli| cli.connect(port, &host, sync_mode, cb))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
