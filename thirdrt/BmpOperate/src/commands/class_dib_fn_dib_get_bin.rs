//! 命令 6「取位图数据」 (GetBmFileBin)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取位图数据",
    eg: "GetBmFileBin",
    explain: "取得该位图的二进制数据，数据格式为BMP文件格式，可以直接把本数据赋值给组件的“图片”/“底图”等属性或写到一个*.bmp文件。失败返回空字节集。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BIN,
    symbol: "bmpoperate_fnDIBGetBin",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, edk::Bytes::default(), |dib| Ok(dib.bitmap()?.bytes().into()));
}
