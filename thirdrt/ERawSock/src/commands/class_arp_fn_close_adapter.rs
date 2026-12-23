//! 命令 12「关闭网络适配器」 (CloseAdapter)
//! 所属数据类型: 1「ARP协议」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "关闭网络适配器",
    eg: "CloseAdapter",
    explain: "关闭打开的网络适配器。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "erawsock_fnCloseAdapter",
    fn: implement,
}

fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {
    crate::state::arp_close_adapter();
    crate::runtime::write_null(ret);
}
