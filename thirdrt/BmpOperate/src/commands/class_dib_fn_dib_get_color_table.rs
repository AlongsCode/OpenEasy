//! 命令 11「取颜色表」 (GetColorTable)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取颜色表",
    eg: "GetColorTable",
    explain: "取得该位图使用的颜色表数据（注意，位深度大于等于16的位图不使用颜色表）。成功返回一个包含颜色表数据的数组，失败返回空数组（成员数为0）。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。",
    owner_type: 0,
    state: CommandState(CommandState::RETURN_ARRAY.raw() | CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_INT,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBGetColorTable",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, Vec::<i32>::new(), |dib| dib.bitmap()?.colors());
}
