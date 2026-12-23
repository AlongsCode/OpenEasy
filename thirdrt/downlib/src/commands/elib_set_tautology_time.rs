//! 命令 1「设重试时间」 (SetTautologyTime)

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "设重试时间",
    eg: "SetTautologyTime",
    explain: "设置重新尝试连接的时间",
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    symbol: "downlib_elib_Set_Tautology_Time",
    args: [
        edk::edk_arg!("重试时间", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "尝试重新连接的时间", 5000),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(1, ret, args) }
}
