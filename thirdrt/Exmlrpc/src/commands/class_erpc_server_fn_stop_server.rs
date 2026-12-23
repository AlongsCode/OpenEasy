//! 命令 2「停止」 (StopServer)
//! 所属数据类型: 0「远程服务」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "停止",
    eg: "StopServer",
    explain: "停止正在工作的服务程序。由于要释放大量的系统资源，该方法执行过程中会有一点延时，应尽量避免在该方法执行过程中，强制关闭主程序。为了正确使用该方法，建议把该方法放在程序的主线程中，同步执行该方法和关闭主程序",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "exmlrpc_fnStopServer",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::runtime::write_null(ret);
    unsafe {
        if let Some(srv) = crate::server::borrow_server_or_init(args) {
            srv.stop();
        }
    }
}
