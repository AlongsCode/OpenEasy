//! 命令 60「置现行目录」 (FtpSetCurrentDir)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置现行目录",
    eg: "FtpSetCurrentDir",
    explain: "设置FTP服务器上的当前目录，设置后可以在其他FTP命令中使用相对路径来指定文件。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpSetCurrentDir",
    args: [
        edk::edk_arg!("FTP目录路径", SDT_TEXT, ArgState::NONE, "FTP目录路径"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(60, ret, args) }
}
