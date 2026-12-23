//! 命令 59「删除目录」 (FtpDelDir)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "删除目录",
    eg: "FtpDelDir",
    explain: "删除FTP服务器上的指定目录。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpDelDir",
    args: [
        edk::edk_arg!("FTP目录路径", SDT_TEXT, ArgState::NONE, "FTP目录路径"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(59, ret, args) }
}
