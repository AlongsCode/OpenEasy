//! 命令 0「创建」 (CreateSocket)
//! 所属数据类型: 0「原始套接字」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建",
    eg: "CreateSocket",
    explain: "将创建一个用于访问指定协议报文的原始套接字。成功返回真，失败返回假。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "erawsock_fnCreateSocket",
    args: [
        edk::edk_arg!("协议类型", SDT_INT, ArgState::NONE, "用来指明所要处理的协议类型。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ok = crate::state::raw_create(args);
    crate::runtime::write_bool(ret, ok);
}
