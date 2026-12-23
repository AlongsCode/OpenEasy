//! 命令 42「限制速度」 (SetRate)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "限制速度",
    eg: "SetRate",
    explain: "限制上传速度。",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "downlib_elib_SetRate",
    args: [
        edk::edk_arg!("速度", SDT_INT, ArgState::NONE, "指定上传速度"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(42, ret, args) }
}
