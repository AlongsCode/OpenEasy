//! 命令 35「添加」 (AddChart)
//! 所属数据类型: 2「Excel图表」

#[edk::edk_cmd(
    name = "添加",
    eg = "AddChart",
    owner_type = 2,
    explain = "在填写完个图表的各属性后，用本方法来正式添加图表到表格中",
    symbol = "eexcel2000_fnCharts_Add",
    const_name = CMD
)]
pub fn implement(unit: edk::UnitRef) -> bool {
    unsafe { crate::runtime::with_charts_mut(unit, |charts| charts.add_chart()).unwrap_or(false) }
}
