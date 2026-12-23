//! 命令 18「断开」 (DisconnectClient)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "断开",
    eg: "DisconnectClient",
    explain: "断开与服务器的连接",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnDisconnectClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(c) = unsafe { crate::client::borrow_client(args) } {
        c.disconnect();
    }
    crate::runtime::write_null(ret);
}
