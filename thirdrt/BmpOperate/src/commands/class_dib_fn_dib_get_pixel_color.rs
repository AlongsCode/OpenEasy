//! 命令 13「取某点颜色」 (GetPixelColor)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取某点颜色",
    eg: "GetPixelColor",
    explain: "取得该位图中某点的实际颜色值，以位图的左上角为坐标原点。注意，对位深度为16的位图，取得的颜色可能有少许误差，这是由16位位图的特殊内部结构决定的。如果指定的像素点坐标越界，将导致调用失败，返回-1。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    symbol: "bmpoperate_fnDIBGetPixelColor",
    args: [
        edk::edk_arg!("横坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
        edk::edk_arg!("纵坐标", SDT_INT, ArgState::NONE, "以像素为单位。如果该参数指定的坐标超出了位图的实际范围，本命令将失败"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let x = crate::abi_adapter::arg::<i32>(args, 1);
    let y = crate::abi_adapter::arg::<i32>(args, 2);
    crate::abi_adapter::with_dib(ret, args, -1i32, |dib| dib.bitmap()?.color(x, y));
}
