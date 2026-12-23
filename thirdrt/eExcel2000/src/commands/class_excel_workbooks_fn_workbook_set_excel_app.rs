//! 命令 6「置程序」 (SetExcelApp)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置程序",
    eg: "SetExcelApp",
    explain: "设置Excel程序，在使用本对象前，一定要确保已经使用本方法设置了Excel程序",
    owner_type: 1,
    ret: SDT_BOOL,
    symbol: "eexcel2000_fnWorkbook_SetExcelApp",
    args: [
        edk::edk_arg!("Excel程序对象", local_type(0), ArgState::NONE, "本参数提供要设置的Excel程序对象"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let wb_unit = crate::com::mdata_to_unit_ref(&args[0]);
        let app_unit = crate::com::mdata_to_unit_ref(&args[1]);
        let app_disp = crate::runtime::with_app_mut(app_unit, |app| app.app.clone()).flatten();
        let ok = crate::runtime::with_workbook_mut(wb_unit, |wb| {
            if let Some(disp) = app_disp.as_ref() {
                wb.set_excel_app(disp)
            } else {
                wb.clear();
                false
            }
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
