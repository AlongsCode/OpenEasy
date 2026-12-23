//! 命令 3「取错误信息」 (GetErrorText)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取错误信息",
    eg: "GetErrorText",
    explain: "在调用本数据类型的其他命令失败后可以随后立即调用本命令取得失败的原因。如果前一个操作是成功的，返回空文本。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_TEXT,
    symbol: "bmpoperate_fnDIBGetErrorText",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::get_error(ret, args);
}
