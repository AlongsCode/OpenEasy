//! 命令 29「置协议版本」 (SetProtocolVersion)
//! 所属数据类型: 1「请求客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置协议版本",
    eg: "SetProtocolVersion",
    explain: "设置客户端连接服务端时使用的 ERPC 协议版本。1=原版 ERPC 1.0（兼容旧服务端），2=ERPC 2.0（默认，带 CRC32C 校验、心跳与控制帧）。应在调用“连接”之前设置。成功返回真，参数非法返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnClientSetProtoVer",
    args: [
        edk::edk_arg!("协议版本", SDT_INT, ArgState::NONE, "协议版本号：1 代表 ERPC 1.0，2 代表 ERPC 2.0（默认）"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let ver = crate::runtime::arg_i32(args, 1, 2);
    let ok = unsafe {
        crate::client::borrow_client_or_init(args)
            .map(|cli| cli.set_protocol_version(ver))
            .unwrap_or(false)
    };
    crate::runtime::write_bool(ret, ok);
}
