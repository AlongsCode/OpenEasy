//! 命令 22「复制到」 (CopyTo)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "复制到",
    eg: "CopyTo",
    explain: "将本位图的某一矩形区域复制到目的位图，成功返回真，失败返回假。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    symbol: "bmpoperate_fnDIBCopyTo",
    args: [
        edk::edk_arg!("欲复制区域的左边", SDT_INT, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("欲复制区域的顶边", SDT_INT, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("欲复制区域的宽度", SDT_INT, ArgState::OPTIONAL, "如果本参数省略，默认值为源位图宽度"),
        edk::edk_arg!("欲复制区域的高度", SDT_INT, ArgState::OPTIONAL, "如果本参数省略，默认值为源位图高度"),
        edk::edk_arg!("复制到的目的位图", local_type(0), ArgState::OPTIONAL, "如果本参数省略，则复制到源位图对象。注意：如果是复制到自身，且欲复制区域和复制到的区域有重叠部分，可能出现重叠复制。"),
        edk::edk_arg!("欲复制到位置左边", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "注意：复制到的矩形不能超出目的位图的区域，否则本命令调用失败"),
        edk::edk_arg!("欲复制到位置顶边", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "注意：复制到的矩形不能超出目的位图的区域，否则本命令调用失败"),
        edk::edk_arg!("透明色", SDT_INT, ArgState::OPTIONAL, "透明色为源位图在复制过程中将被忽略的颜色。如果本参数省略，不使用透明色。"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::copy_to(ret, args);
}
