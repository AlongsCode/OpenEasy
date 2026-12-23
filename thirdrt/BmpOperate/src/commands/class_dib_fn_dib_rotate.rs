//! 命令 28「旋转」 (Rotate)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "旋转",
    eg: "Rotate",
    explain: "把一个位图旋转一个角度，并返回旋转后的位图。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。注意：对一个位图进行旋转后会有少许失真。如果本旋转算法的精度无法满足要求，请根据实际情况用“取某点颜色/索引”、“置某点颜色/索引”结合相应的的旋转算法进行操作",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: local_type(0),
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBRotate",
    args: [
        edk::edk_arg!("旋转角度", SDT_FLOAT, ArgState::NONE, "正值代表正时针旋转，负值代表逆时针旋转"),
        edk::edk_arg!("背景填充颜色", SDT_INT, ArgState::NONE, "如果位图经过旋转后尺寸变大，新增的部分将用该颜色填充"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let angle = crate::abi_adapter::arg::<f32>(args, 1);
    let background = crate::abi_adapter::arg::<i32>(args, 2);
    crate::abi_adapter::with_bitmap_result(ret, args, |bitmap| bitmap.rotate(angle, background));
}
