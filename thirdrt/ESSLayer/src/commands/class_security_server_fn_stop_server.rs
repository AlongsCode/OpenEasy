//! 命令 2「停止」 (StopServer)
//! 所属数据类型: 0「保密服务器」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "停止",
    eg: "StopServer",
    explain: "停止服务器，释放已绑定端口",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnStopServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(s) = unsafe { crate::server::borrow_server(args) } {
        s.stop();
    }
    crate::runtime::write_null(ret);
}
