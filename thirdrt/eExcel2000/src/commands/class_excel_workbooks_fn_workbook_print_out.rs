//! 命令 18「打印」 (PrintOut)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "打印",
    eg: "PrintOut",
    explain: "打印当前文档",
    owner_type: 1,
    symbol: "eexcel2000_fnWorkbook_PrintOut",
    args: [
        edk::edk_arg!("开始页号", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "打印的开始页号", -1),
        edk::edk_arg!("终止页号", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "打印的终止页号", -1),
        edk::edk_arg!("打印份数", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "要打印的份数", 1),
        edk::edk_arg!("打印预览", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果为真则Microsoft Excel 打印指定对象之前进行打印预览。如果为假，或者省略此参数则立即打印该对象", 1),
        edk::edk_arg!("活动打印机", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "设置活动打印机的名称"),
        edk::edk_arg!("输出文件", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果为真则打印输出到文件。如果没有指定 \"输出文件名\"，则Microsoft Excel将提示用户输入要输出文件的文件名"),
        edk::edk_arg!("逐份打印", SDT_BOOL, ArgState::HAS_DEFAULT_VALUE, "如果为真则逐份打印每份副本"),
        edk::edk_arg!("输出文件名", SDT_TEXT, ArgState::HAS_DEFAULT_VALUE, "如果将\"输出文件\"设置为 真，则本参数指定要打印到的文件名"),
    ],
    text_defaults: [(4, ""), (7, "")],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if args.is_empty() {
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let from = args.get(1).map(|a| a.value.int_val).unwrap_or(-1);
        let to = args.get(2).map(|a| a.value.int_val).unwrap_or(-1);
        let copies = args.get(3).map(|a| a.value.int_val).unwrap_or(1);
        let preview = args
            .get(4)
            .map(|a| a.value.bool_val != 0)
            .unwrap_or(true);
        let printer = args.get(5).map(|a| crate::com::mdata_to_str(a)).unwrap_or_default();
        let to_file = args
            .get(6)
            .map(|a| a.value.bool_val != 0)
            .unwrap_or(false);
        let collate = args
            .get(7)
            .map(|a| a.value.bool_val != 0)
            .unwrap_or(false);
        let out_file = args.get(8).map(|a| crate::com::mdata_to_str(a)).unwrap_or_default();
        let _ = crate::runtime::with_workbook_mut(unit, |wb| {
            wb.print_out(from, to, copies, preview, &printer, to_file, collate, &out_file);
        });
    }
}
