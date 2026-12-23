//! 命令 24「限制速度」 (SetDownRate)
//! 所属数据类型: 0「下载对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "限制速度",
    eg: "SetDownRate",
    explain: "限制下载速度。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_SetDownRate",
    args: [
        edk::edk_arg!("速度", SDT_INT, ArgState::NONE, "限制后的速度，单位为 字节/秒"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(24, ret, args) }
}
