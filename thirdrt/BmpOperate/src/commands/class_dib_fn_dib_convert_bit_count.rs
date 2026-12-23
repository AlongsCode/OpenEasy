//! 命令 21「转换位深度」 (SetBitCount)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "转换位深度",
    eg: "SetBitCount",
    explain: "转换本位图对象的颜色位深度，并返回转换后的对象。失败返回空位图对象。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    symbol: "bmpoperate_fnDIBConvertBitCount",
    args: [
        edk::edk_arg!("欲转换为的位深度", SDT_SHORT, ArgState::NONE, "本参数的有效值请参看本数据类型的“取位深度”命令"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let depth = crate::abi_adapter::arg::<i16>(args, 1);
    crate::abi_adapter::with_bitmap_result(ret, args, |bitmap| bitmap.convert_depth(depth));
}
