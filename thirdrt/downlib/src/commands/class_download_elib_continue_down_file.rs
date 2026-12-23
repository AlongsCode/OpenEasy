//! 命令 21「继续下载任务」 (ContinueDownFile)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "继续下载任务",
    eg: "ContinueDownFile",
    explain: "继续一个下载文件的任务,当前支持HTTP，FTP，MMS，RTSP协议。成功返回真，失败返回假。注意：继续下载时默认线程数不是根据任务参数中的默认线程数进行设置的，而是根据任务信息中的没有完成的断点信息的数量进行设置的。断点的数量则是根据任务自本次运行以前开启的线程的总数减去已经完成下载任务的线程数获得的",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_ContinueDownFile",
    args: [
        edk::edk_arg!("配置信息", local_type(3), ArgState::NONE, "配置任务相关信息"),
        edk::edk_arg!("任务数据", SDT_BIN, ArgState::NONE, "本参数是通过“停止任务”命令所获得的任务数据"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(21, ret, args) }
}
