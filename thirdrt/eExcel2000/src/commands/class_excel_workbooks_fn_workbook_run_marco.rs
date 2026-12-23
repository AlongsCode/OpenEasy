//! 命令 8「运行宏」 (RunMacro)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "运行宏",
    eg: "RunMacro",
    explain: "用于执行用 Visual Basic 或 Microsoft Excel 4.0 宏语言编写的宏",
    owner_type: 1,
    state: CommandState(CommandState::OS_WIN.raw() | CommandState::ALLOW_APPEND_NEW_ARG.raw()),
    ret: SDT_BOOL,
    symbol: "eexcel2000_fnWorkbook_RunMarco",
    args: [
        edk::edk_arg!("宏名", SDT_TEXT, ArgState::NONE, "宏的名称，该宏必须在Excel文档中存在"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 || args[1].dt_data_type != SDT_TEXT {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let macro_name = crate::com::mdata_to_str(&args[1]);
        let mut extra = Vec::new();
        for arg in args.iter().skip(2).take(20) {
            let Some(v) = crate::com::mdata_to_variant(arg) else {
                crate::com::write_bool_ret(ret, false);
                return;
            };
            extra.push(v);
        }
        let ok = crate::runtime::with_workbook_mut(unit, |wb| wb.run_macro(&macro_name, &extra))
            .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
