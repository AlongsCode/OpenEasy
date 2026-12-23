//! 命令 63「移动文件」 (FtpMoveFile)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "移动文件",
    eg: "FtpMoveFile",
    explain: "移动文件或目录到新的位置",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpMoveFile",
    args: [
        edk::edk_arg!("旧文件路径", SDT_TEXT, ArgState::NONE, "旧文件路径"),
        edk::edk_arg!("新文件路径", SDT_TEXT, ArgState::NONE, "新文件路径"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(63, ret, args) }
}
