//! 命令 23「废弃_取指针」 (GetPointers)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "废弃_取指针",
    eg: "GetPointers",
    explain: "此 Windows 命令已废弃。保留原编号和参数签名。",
    owner_type: 0,
    state: CommandState(CommandState::HIDDEN.raw() | CommandState::OS_WIN.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetPointers",
    args: [
        edk::edk_arg!("位图信息头指针", SDT_INT, ArgState::RECEIVE_VAR, "该参数接收一个指向“位图信息头(BITMAPINFOHEADER)”结构的指针，也是指向BITMAPINFO结构的指针"),
        edk::edk_arg!("像素点阵数据指针", SDT_INT, ArgState::RECEIVE_VAR, "该参数接收一个指向位图实际像素点阵数据的指针。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::deprecated(ret, args, false);
}
