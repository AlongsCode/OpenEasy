//! 命令 11「取客户数组」 (GetAllClient)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户数组",
    eg: "GetAllClient",
    explain: "取得当前连接到服务器的所有客户端的句柄。该方法执行成功返回真，执行失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "exmlrpc_fnGetAllClient",
    args: [
        edk::edk_arg!("客户句柄数组", SDT_INT, ArgState::RECEIVE_VAR_ARRAY, "连接到当前的服务程序的所有客户端的句柄数组，该参数作为“取客户数组”的返回值"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let list = unsafe {
        crate::server::borrow_server_or_init(args)
            .map(|srv| srv.get_all_clients())
            .unwrap_or_default()
    };
    let ok = crate::runtime::write_byref_i32_array(args, 1, &list);
    crate::runtime::write_bool(ret, ok);
}
