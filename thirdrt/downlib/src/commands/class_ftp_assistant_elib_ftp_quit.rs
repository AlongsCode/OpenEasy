//! 命令 55「断开FTP服务器」 (FtpQuit)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "断开FTP服务器",
    eg: "FtpQuit",
    explain: "断开通过“连接FTP服务器”命令建立的到互联网上FTP服务器的连接",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpQuit",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(55, ret, args) }
}
