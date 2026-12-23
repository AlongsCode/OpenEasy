//! 命令 10「取客户数」 (GetClientCount)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户数",
    eg: "GetClientCount",
    explain: "取得当前连接到服务器的客户端数量。该方法正确执行，返回大于等于0的整数值，如果发生错误返回-1",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "exmlrpc_fnGetClientCount",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let cnt = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.get_client_count())
            .unwrap_or(-1)
    };
    crate::runtime::write_i32(ret, cnt);
}
