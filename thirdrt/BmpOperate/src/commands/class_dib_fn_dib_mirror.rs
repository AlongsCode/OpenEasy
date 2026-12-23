//! 命令 25「镜像」 (Mirror)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "镜像",
    eg: "Mirror",
    explain: "将该位图做水平/垂直镜像，并返回镜像后的新位图。失败返回空位图。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBMirror",
    args: [
        edk::edk_arg!("是否水平镜像", SDT_BOOL),
        edk::edk_arg!("是否垂直镜像", SDT_BOOL),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let horizontal = crate::abi_adapter::arg::<bool>(args, 1);
    let vertical = crate::abi_adapter::arg::<bool>(args, 2);
    crate::abi_adapter::with_bitmap_result(ret, args, |bitmap| bitmap.mirror(horizontal, vertical));
}
