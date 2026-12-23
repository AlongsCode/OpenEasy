//! 命令 6「取客户句柄」 (GetClientHandle)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取客户句柄",
    eg: "GetClientHandle",
    explain: "取得触发处理函数的客户端句柄。该方法必须在服务程序的“处理函数”中使用。正确执行返回客户的句柄，出错返回-1",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "esslayer_fnGetClientHandle",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let handle = unsafe { crate::server::borrow_server(args) }
        .map(|s| s.get_client_handle())
        .unwrap_or(-1);
    crate::runtime::write_i32(ret, handle);
}
