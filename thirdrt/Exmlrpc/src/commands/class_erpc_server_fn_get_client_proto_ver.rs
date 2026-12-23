//! 命令 31「取客户协议版本」 (GetClientProtocolVersion)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户协议版本",
    eg: "GetClientProtocolVersion",
    explain: "根据客户句柄返回该连接自动识别出的协议版本：1 代表原版 ERPC 1.0，2 代表 ERPC 2.0，0 代表尚未识别或客户已断开",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnServerGetClientProtoVer",
    args: [
        edk::edk_arg!("客户句柄", SDT_INT, ArgState::NONE, "客户端的句柄值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let handle = crate::runtime::arg_i32(args, 1, 0);
    let ver = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.get_client_protocol_version(handle))
            .unwrap_or(0)
    };
    crate::runtime::write_i32(ret, ver);
}
