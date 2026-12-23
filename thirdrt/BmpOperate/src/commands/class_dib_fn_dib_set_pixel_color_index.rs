//! 命令 18「置某点颜色索引」 (SetPixelColorIndex)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置某点颜色索引",
    eg: "SetPixelColorIndex",
    explain: "参看“取某点颜色索引”。成功返回真，否则返回假。如果该位图不使用颜色表或参数3指定的颜色索引超出了该位图颜色表的最大索引，本命令调用失败。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBSetPixelColorIndex",
    args: [
        edk::edk_arg!("横坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
        edk::edk_arg!("纵坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
        edk::edk_arg!("欲置入的值", SDT_INT),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let x = crate::abi_adapter::arg::<i32>(args, 1);
    let y = crate::abi_adapter::arg::<i32>(args, 2);
    let value = crate::abi_adapter::arg::<i32>(args, 3);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.bitmap()?.set_index(x, y, value)?;
        Ok(true)
    });
}
