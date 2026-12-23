//! 命令 30「取纵向分辨率」 (GetVertResolution)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取纵向分辨率",
    eg: "GetVertResolution",
    explain: "取出本位图的纵向分辨率。分辨率一般在打印时用到。单位为“像素/米”",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetVertResolution",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, -1i32, |dib| Ok(dib.bitmap()?.resolution(42)));
}
