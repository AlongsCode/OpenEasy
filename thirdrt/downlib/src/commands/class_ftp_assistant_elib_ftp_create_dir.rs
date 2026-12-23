//! 命令 58「创建目录」 (FtpCreateDir)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "创建目录",
    eg: "FtpCreateDir",
    explain: "在FTP服务器上指定位置处创建新的目录。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpCreateDir",
    args: [
        edk::edk_arg!("FTP目录路径", SDT_TEXT, ArgState::NONE, "FTP目录路径"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(58, ret, args) }
}
