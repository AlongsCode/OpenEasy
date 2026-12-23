//! 命令 57「文件改名」 (FtpReFileName)
//! 所属数据类型: 2「FTP辅助对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "文件改名",
    eg: "FtpReFileName",
    explain: "更改FTP服务器上指定文件的名称。成功返回真，失败返回假",
    owner_type: 2,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_FtpReFileName",
    args: [
        edk::edk_arg!("欲改名的FTP文件", SDT_TEXT, ArgState::NONE, "本参数指定FTP服务器上欲改名文件的路径"),
        edk::edk_arg!("新文件名称", SDT_TEXT, ArgState::NONE, "本参数指定欲改为的文件名称"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(57, ret, args) }
}
