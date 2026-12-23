//! 命令 9「取位深度」 (GetBitCount)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取位深度",
    eg: "GetBitCount",
    explain: "取得该位图中颜色的位深度。失败返回-1。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。有效的返回值及其含义如下：\r\n\t1：  单色；\r\n\t4：  4位色（16色）；\r\n\t8：  8位色（256色）；\r\n\t16： 16位色（65536色）；\r\n\t24： 24位色（16777216色）；\r\n\t32： 32位色（4294967296色）。\r\n\t",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_SHORT,
    symbol: "bmpoperate_fnDIBGetBitCount",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, -1i16, |dib| Ok(dib.bitmap()?.depth()));
}
