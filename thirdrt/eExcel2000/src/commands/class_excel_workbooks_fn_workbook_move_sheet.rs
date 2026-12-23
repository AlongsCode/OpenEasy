//! 命令 23「移动表格」 (Move)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "移动表格",
    eg: "Move",
    explain: "把由“表格序号”属性指定的当前表格，移到工作簿的另一位置",
    owner_type: 1,
    symbol: "eexcel2000_fnWorkbook_MoveSheet",
    args: [
        edk::edk_arg!("表格序号", SDT_ALL, ArgState::NONE, "表格序号或名称"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if args.len() < 2 {
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let key = if args[1].dt_data_type == SDT_TEXT {
            let name = crate::com::mdata_to_str(&args[1]);
            if name.is_empty() {
                return;
            }
            crate::com::Variant::from_str(&name)
        } else if let Some(idx) = crate::com::mdata_to_i32(&args[1]) {
            crate::com::Variant::from_i16(idx as i16)
        } else {
            return;
        };
        let _ = crate::runtime::with_workbook_mut(unit, |wb| wb.move_sheet_after(key));
    }
}
