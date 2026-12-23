//! 命令 24「旋转90度」 (Rotate90)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "旋转90度",
    eg: "Rotate90",
    explain: "将该位图顺时针或逆时针旋转90度，并返回旋转后的位图，失败返回空位图。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBRotate90",
    args: [
        edk::edk_arg!("是否顺时针旋转", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "真，顺时针方向旋转；假，逆时针", 1),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let clockwise = crate::abi_adapter::arg::<Option<bool>>(args, 1).unwrap_or(true);
    crate::abi_adapter::with_bitmap_result(ret, args, |bitmap| bitmap.rotate90(clockwise));
}
