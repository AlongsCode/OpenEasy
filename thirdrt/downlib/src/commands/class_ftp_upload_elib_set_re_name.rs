//! 命令 46「设新文件名」 (SetNewName)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "设新文件名",
    eg: "SetNewName",
    explain: "本命令用来设置新的上传文件名",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_SetReName",
    args: [
        edk::edk_arg!("新文件名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "上传到服务器的文件的新名"),
    ],
    text_defaults: [(0, "newfile")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(46, ret, args) }
}
