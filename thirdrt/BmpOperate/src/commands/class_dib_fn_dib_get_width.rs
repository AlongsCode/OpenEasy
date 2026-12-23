//! 命令 7「取宽度」 (GetWidth)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取宽度",
    eg: "GetWidth",
    explain: "取得该位图的实际宽度，失败返回-1。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "bmpoperate_fnDIBGetWidth",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, -1i32, |dib| Ok(dib.bitmap()?.width()));
}
