//! 命令 16「是否为空」 (IsEmpty)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "是否为空",
    eg: "IsEmpty",
    explain: "如果该位图尚功创建或载入（即为空），返回真，否则返回假",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBIsEmpty",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, true, |dib| Ok(dib.empty()));
}
