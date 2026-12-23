//! 命令 17「打印」 (PrintOut)
//! 所属数据类型: 1「PPT文稿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打印",
    eg: "PrintOut",
    explain: "打印文稿",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eppt2000_fnPre_PrintOut",
    args: [
        edk::edk_arg!("开始页码", SDT_INT, ArgState::NONE, "打印的开始页码"),
        edk::edk_arg!("终止页码", SDT_INT, ArgState::NONE, "打印的终止页码"),
        edk::edk_arg!("打印文件名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "如果指定此参数，则要打印的文件将被输出到文件而非打印机。省略此参数时(空文本)，文件被传送至打印机"),
        edk::edk_arg!("打印份数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "需要打印的份数", 1),
        edk::edk_arg!("逐份打印", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "此参数设为\"真\"时，将逐份地打印演示文稿，否则多份并行打印", 1),
    ],
    text_defaults: [(2, "")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 3 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let from = crate::com::arg_i32(args, 1, 1);
        let to = crate::com::arg_i32(args, 2, 1);
        let file = crate::com::arg_str(args, 3, "");
        let copies = crate::com::arg_i32(args, 4, 1);
        let collate = crate::com::arg_bool(args, 5, true);
        let ok = crate::runtime::with_pre_mut(unit, |pre| {
            pre.print_out(from, to, &file, copies, collate)
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
