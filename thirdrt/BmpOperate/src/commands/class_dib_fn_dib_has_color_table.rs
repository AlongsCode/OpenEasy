//! 命令 15「是否使用颜色表」 (IsHasColorTable)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "是否使用颜色表",
    eg: "IsHasColorTable",
    explain: "位深度小于16的位图使用颜色表，否则不使用。调用本命令后可能产生三种情况：\r\n\t1. 位图尚未创建/载入（即位图为空）。返回假，且设置“错误信息”为非空文本，随后调用“取错误信息”将取回该错误说明信息。\r\n\t2. 位图已经创建，该位图使用颜色表。返回真。\r\n\t3. 位图已经创建，该位图不使用颜色表。返回假。如果随后调用“取错误信息”将返回空文本。",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBHasColorTable",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    crate::abi_adapter::with_dib(ret, args, false, |dib| Ok(dib.bitmap()?.has_palette()));
}
