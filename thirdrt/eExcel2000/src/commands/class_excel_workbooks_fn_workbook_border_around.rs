//! 命令 30「置单元格边框」 (BorderAround)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "置单元格边框",
    eg: "BorderAround",
    explain: "设置单元格边框，范围由属性“首单元格”“尾单元格”指定",
    owner_type: 1,
    symbol: "eexcel2000_fnWorkbook_BorderAround",
    args: [
        edk::edk_arg!("线条样式", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "边框的线条样式。可为下列 XlLineStyle 常量之一：1、#连续线；-4115、#划线；4、#点划线；5、#点点划线；-4118、#点线；-4119、#双线；13、#斜点划线；-4142、#无样式；", 1),
        edk::edk_arg!("边框粗细", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "边框的粗细。可为下列 XlBorderWeight 常量之一：1、#毛发；-4138、#中等；4、#粗；2、#细；", 2),
        edk::edk_arg!("RGB颜色", SDT_INT, ArgState::HAS_DEFAULT_VALUE, "以 RGB 值指定边框的颜色"),
    ],
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        crate::com::write_null_ret(ret);
        if args.is_empty() {
            return;
        }
        let unit = crate::com::mdata_to_unit_ref(&args[0]);
        let line_style = args.get(1).map(|a| a.value.int_val).unwrap_or(1);
        let weight = args.get(2).map(|a| a.value.int_val).unwrap_or(2);
        let rgb = args.get(3).map(|a| a.value.int_val).unwrap_or(0);
        let _ = crate::runtime::with_workbook_mut(unit, |wb| {
            wb.border_around(line_style, weight, rgb);
        });
    }
}
