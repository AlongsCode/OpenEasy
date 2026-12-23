//! 命令 56「删除文件」 (FtpDelFile)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "删除文件",
    eg: "FtpDelFile",
    explain: "删除FTP服务器上的指定文件。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpDelFile",
    args: [
        edk::edk_arg!("欲删除的FTP文件", SDT_TEXT, ArgState::NONE, "本参数指定在FTP服务器上欲删除文件的路径"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(56, ret, args) }
}
