//! 命令 33「取图表对象」 (GetChart)
//! 所属数据类型: 2「Excel图表」

use edk::abi::*;

edk::edk_raw_cmd! {
    name: "取图表对象",
    eg: "GetChart",
    explain: "获取Excel提供的Chart对象。与易语言“对象”数据类型兼容，可交互操作",
    owner_type: 2,
    ret: 0x00010030u32,
    symbol: "eexcel2000_fnCharts_GetChart",
    fn: implement,
}

fn implement(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let disp = args
            .first()
            .and_then(|a| {
                crate::runtime::with_charts_mut(crate::com::mdata_to_unit_ref(a), |s| {
                    s.chart.clone()
                })
            })
            .flatten();
        crate::com::write_com_object_ret(ret, disp.as_ref());
    }
}
