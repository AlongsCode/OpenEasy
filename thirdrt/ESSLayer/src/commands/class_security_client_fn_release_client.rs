//! 命令 22「客户端的析构函数」 (ReleaseClient)
//! 所属数据类型: 1「保密客户端」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "客户端的析构函数",
    eg: "ReleaseClient",
    explain: "如果客户端没有关闭的话，自动关闭",
    owner_type: 1,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OBJECT_FREE.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "esslayer_fnReleaseClient",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::client::release_client_slot(args);
    }
    crate::runtime::write_null(ret);
}
