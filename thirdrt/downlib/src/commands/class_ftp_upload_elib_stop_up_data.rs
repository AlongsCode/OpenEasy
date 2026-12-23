//! 命令 41「停止上传」 (StopUpData)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "停止上传",
    eg: "StopUpData",
    explain: "停止一个上传文件的任务,当前支持FTP协议。成功返回真，失败返回假",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_StopUpData",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(41, ret, args) }
}
