//! 命令 29「取横向分辨率」 (GetHorzResolution)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取横向分辨率",
    eg: "GetHorzResolution",
    explain: "取出本位图的横向分辨率。分辨率一般在打印时用到。单位为“像素/米”",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetHorzResolution",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, -1i32, |dib| Ok(dib.bitmap()?.resolution(38)));
}
