//! 命令 23「减少线程」 (DecreaseDownThread)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "减少线程",
    eg: "DecreaseDownThread",
    explain: "减少一个下载线程, 当前支持HTTP，FTP，MMS协议。当只有一个下载线程工作时，将不能结束这个线程",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_DecDownThread",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(23, ret, args) }
}
