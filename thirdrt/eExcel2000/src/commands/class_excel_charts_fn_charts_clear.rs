//! 命令 32「释放」 (Release)
//! 所属数据类型: 2「Excel图表」

#[edk::edk_cmd(
    name = "释放",
    eg = "Release",
    owner_type = 2,
    explain = "将本对象释放。再次使用的时候需再次使用\"置表格\"方法",
    symbol = "eexcel2000_fnCharts_Clear",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) {
    unsafe {
        let _ = crate::runtime::with_charts_mut(unit, |charts| charts.clear());
    }
}
