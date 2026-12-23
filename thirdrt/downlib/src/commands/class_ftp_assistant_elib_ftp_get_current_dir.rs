//! 命令 61「取现行目录」 (FtpGetCurrentDir)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取现行目录",
    eg: "FtpGetCurrentDir",
    explain: "返回FTP服务器上的当前目录。成功返回目录路径，失败返回空文本",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "downlib_elib_FtpGetCurrentDir",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(61, ret, args) }
}
