//! 命令 31「置横向分辨率」 (GetHorzResolution)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置横向分辨率",
    eg: "GetHorzResolution",
    explain: "设置出本位图的横向分辨率。分辨率一般在打印时用到。单位为“像素/米”",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBSetHorzResolution",
    args: [
        edk::edk_arg!("分辨率", SDT_INT, ArgState::NONE, "单位为“像素/米”"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let value = crate::abi_adapter::arg::<i32>(args, 1);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.bitmap()?.set_resolution(38, value);
        Ok(true)
    });
}
