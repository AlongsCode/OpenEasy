//! 命令 22「增加线程」 (AddDownThread)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "增加线程",
    eg: "AddDownThread",
    explain: "增加一个下载线程,当前支持HTTP，FTP，MMS协议。如果最大块的长度小于接收大小的2倍时将不能开启新线程注意：下载线程原则上可以无限增加，但是请您根据您的实际情况谨慎使用。不要过多或过与频繁的增加线程，否则不但不能提高效率，相反会影响系统的稳定",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_AddDownThread",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(22, ret, args) }
}
