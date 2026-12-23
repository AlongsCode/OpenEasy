//! 命令 14「取某点颜色索引」 (GetPixelColorIndex)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取某点颜色索引",
    eg: "GetPixelColorIndex",
    explain: "取得该位图中某点的颜色在颜色表中的索引，以位图的左上角为坐标原点。失败返回-1。对使用颜色表的位图调用本命令比调用“取某点颜色”执行速度更快。对不使用颜色表的位图调用该方法将导致调用失败。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetPixelColorIndex",
    args: [
        edk::edk_arg!("横坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
        edk::edk_arg!("纵坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let x = crate::abi_adapter::arg::<i32>(args, 1);
    let y = crate::abi_adapter::arg::<i32>(args, 2);
    crate::abi_adapter::with_dib(ret, args, -1i32, |dib| dib.bitmap()?.index(x, y));
}
