//! 命令 33「设新文件名」 (SetNewName)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "设新文件名",
    eg: "SetNewName",
    explain: "本命令用来设置新的本地文件名。本命令必须是在处理“存在同名文件”这个消息的过程中使用。并且返回 #设置新名",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_SetNewFileName",
    args: [
        edk::edk_arg!("新文件名", SDT_TEXT, ArgState::NONE, "新的本地文件名"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(33, ret, args) }
}
