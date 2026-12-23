//! 命令 10「取工作簿对象」 (GetBook)
//! 所属数据类型: 1「Excel工作簿」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取工作簿对象",
    eg: "GetBook",
    explain: "获取Excel提供的Workbook对象。与易语言“对象”数据类型兼容，可交互操作",
    owner_type: 1,
    ret: 0x00010030u32,
    symbol: "eexcel2000_fnWorkbook_GetBook",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args
            .first()
            .and_then(|a| {
                crate::runtime::with_workbook_mut(crate::com::mdata_to_unit_ref(a), |wb| {
                    wb.book.clone()
                })
            })
            .flatten();
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
