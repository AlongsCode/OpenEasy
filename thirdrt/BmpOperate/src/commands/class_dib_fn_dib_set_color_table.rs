//! 命令 19「置颜色表」 (SetColorTable)
//! 所属数据类型: 0「位图」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置颜色表",
    eg: "SetColorTable",
    explain: "参看“取颜色表”。成功返回真，否则返回假。如果该位图不使用颜色表或指定的颜色表格式错误，本命令调用失败。如果失败，随后立即调用本对象的“取错误信息”命令将取得一个非空文本，该文本为失败的原因。\r\n    注意，操作位图的颜色表需要对位图格式有一定的了解，错误的操作可能会破坏位图数据，请参阅相关资料",
    owner_type: 0,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw()),
    ret: SDT_BOOL,
    level: CommandLevel::HIGH,
    symbol: "bmpoperate_fnDIBSetColorTable",
    args: [
        edk::edk_arg!("欲置入的颜色表数据", SDT_INT, ArgState::RECEIVE_ARRAY_DATA),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    let colors = crate::abi_adapter::arg::<edk::marshal::ArrayRef<'_, i32>>(args, 1);
    crate::abi_adapter::with_dib(ret, args, false, |dib| {
        dib.bitmap()?.set_colors(&colors.to_vec())?;
        Ok(true)
    });
}
