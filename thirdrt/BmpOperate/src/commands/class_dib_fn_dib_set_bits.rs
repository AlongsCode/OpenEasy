//! 命令 20「置像素点阵」 (SetBits)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置像素点阵",
    eg: "SetBits",
    explain: "参看“取像素点阵”。成功返回真，否则返回假。如果指定数据的格式错误，本命令调用失败。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。\r\n    注意，操作位图的像素点阵需要对位图格式有一定的了解，错误的操作可能会破坏位图数据，请参阅相关资料",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBSetBits",
    args: [
        edk::edk_arg!("欲置入的点阵数据", SDT_BIN),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let bits = crate::abi_adapter::arg::<&[u8]>(args, 1);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.bitmap()?.set_bits(bits)?;
        Ok(true)
    });
}
