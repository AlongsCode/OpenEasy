//! 命令 17「置某点颜色」 (SetPixelColor)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置某点颜色",
    eg: "SetPixelColor",
    explain: "参看“取某点颜色”。成功返回真，否则返回假。注意，如果参数3所指定的颜色值不被当前位图格式所支持，系统会自动选择最接近的有效颜色",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBSetPixelColor",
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
        dib.bitmap()?.set_color(x, y, value)?;
        Ok(true)
    });
}
