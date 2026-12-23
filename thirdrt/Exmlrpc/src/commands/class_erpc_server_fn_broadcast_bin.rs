//! 命令 32「广播字节集」 (BroadcastBinary)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "广播字节集",
    eg: "BroadcastBinary",
    explain: "向所有当前在线的客户端广播字节集数据（自动按每个连接识别出的 ERPC 1.0/2.0 协议编码），返回成功投递发送队列的客户端数量",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnServerBroadcastBin",
    args: [
        edk::edk_arg!("发送信息", SDT_BIN, ArgState::NONE, "欲广播给在线客户端的字节集数据"),
        edk::edk_arg!("排除客户句柄", SDT_INT, ArgState::OPTIONAL, "可选：跳过该句柄对应的客户端（<=0 或省略则向全部在线客户端广播）"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let payload = crate::runtime::arg_bin_bytes(args, 1);
    let exclude = crate::runtime::arg_i32(args, 2, 0);
    let sent = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.broadcast(&payload, exclude))
            .unwrap_or(0)
    };
    crate::runtime::write_i32(ret, sent);
}
