//! 命令 31「置表格」 (SetSheet)
//! 所属数据类型: 2「Excel图表」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置表格",
    eg: "SetSheet",
    explain: "设置表格，成功返回真，失败返回假，注意：在使用本对象的任何方法及属性前必须先使用本方法",
    owner_type: 2,
    symbol: "eexcel2000_fnCharts_SetSheet",
    args: [
        edk::edk_arg!("工作簿", local_type(1), ArgState::NONE, "本参数提供要设置的工作簿对象"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 {
            crate::com::write_bool_ret(ret, false);
            return;
        }
        let charts_unit = crate::com::mdata_to_unit_ref(&args[0]);
        let wb_unit = crate::com::mdata_to_unit_ref(&args[1]);
        let sheet_disp = crate::runtime::with_workbook_mut(wb_unit, |wb| wb.sheet.clone()).flatten();
        let ok = crate::runtime::with_charts_mut(charts_unit, |charts| {
            if let Some(sh) = sheet_disp.as_ref() {
                charts.set_sheet(sh)
            } else {
                charts.clear();
                false
            }
        })
        .unwrap_or(false);
        crate::com::write_bool_ret(ret, ok);
    }
}
