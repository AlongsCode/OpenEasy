//! 命令 43「取上传速度」 (GetRate)
//! 所属数据类型: 1「FTP上传对象」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取上传速度",
    eg: "GetRate",
    explain: "获得上传速度,本命令获得的速度为即时速度。如，每间隔1秒调用一次本命令，那么获得的值表示1秒内收到的数据间隔2秒则表示2秒内收到的数据",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "downlib_elib_GetRate",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe { crate::runtime::run(43, ret, args) }
}
