//! 命令 20「停止指定任务」 (StopDownFile)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "停止指定任务",
    eg: "StopDownFile",
    explain: "停止一个下载文件的任务,当前支持HTTP，FTP协议。成功返回真，失败返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_StopDownFile",
    args: [
        edk::edk_arg!("任务数据", SDT_BIN, ArgState::RECEIVE_VAR, "本参数是用于保存下载任务的相关数据的"),
        edk::edk_arg!("执行方式", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "本参数无意义", 2),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(20, ret, args) }
}
