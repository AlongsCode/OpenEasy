//! 命令 12「取像素点阵」 (GetBits)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取像素点阵",
    eg: "GetBits",
    explain: "取得该位图中代表实际像素点阵的数据，该数据的排列格式取决于该位图的位深度和实际宽度，具体请参阅相关资料。失败返回空字节集。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BIN,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetBits",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, edk::Bytes::default(), |dib| Ok(dib.bitmap()?.bits().into()));
}
