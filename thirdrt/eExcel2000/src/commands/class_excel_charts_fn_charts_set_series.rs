//! 命令 34「设置系列」 (SetSeries)
//! 所属数据类型: 2「Excel图表」

#[edk::edk_cmd(
    name = "设置系列",
    eg = "SetSeries",
    owner_type = 2,
    explain = "设置一个系列的系列名和系列标志",
    symbol = "eexcel2000_fnCharts_SetSeries",
    const_name = CMD
)]
pub fn implement(
    unit: edk::UnitRef,
    #[arg(name = "系列ID", explain = "系列的标识")] id: i32,
    #[arg(name = "系列名", explain = "系列的名称")] name: &str,
    #[arg(name = "数据标签", explain = "数据的标签")] data_labels: i32,
) -> bool {
    unsafe {
        crate::runtime::with_charts_mut(unit, |charts| charts.set_series(id, name, data_labels))
            .unwrap_or(false)
    }
}
