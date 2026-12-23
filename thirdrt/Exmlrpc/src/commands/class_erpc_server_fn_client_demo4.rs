//! 命令 28「置超时时间」 (ServerSetTimeout)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置超时时间",
    eg: "ServerSetTimeout",
    explain: "设置网络超时时间。不同的网络环境下的网络传输的情况是不同的，而且局域网和互联网的差别是相当大的，所以在不同的网络环境下要设置相应的超时时间。这里指的超时时间是指服务器和客户端一次交互的超时时间，一般的收发数据服务器要和客户端进行多次交互才能完成，每次最多能够收发10K左右的字节，每次交互都会检查是否超时。这个设置非常重要，如果设置的不合理，会影响服务器的性能，默认情况下服务器的超时时间为300毫秒",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnClientDemo4",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ms = crate::runtime::arg_i32(args, 1, 30_000);
    let ok = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.set_timeout_ms(ms))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
