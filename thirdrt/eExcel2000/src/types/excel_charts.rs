//! 数据类型 2「Excel图表」 (ExcelCharts)

use edk::abi::*;

static CMDS_INDEX: [i32; 5] = [31, 32, 33, 34, 35];

static PROPERTIES: [UnitProperty; 21] = edk::edk_host_public_props![
    edk::edk_unit_prop!("图表类型", "ChartType", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表类型，为51~112的数字,具体请参见Excel开发文档的XlChartType 常量，为以下常量之一：51、#簇状柱形图；52、#三维簇状柱形图；53、#百分比堆积柱形图；54、#三维堆积柱形图；55、#三维堆积柱形图；56、#三维百分比堆积柱形图；57、#簇状条形图；58、#堆积条形图；60、#三维簇状条形图；61、#三维堆积条形图；62、#三维百分比堆积条形图；63、#堆积折线图；64、#百分比堆积折线图；65、#数据点折线图；66、#堆积数据点折线图；67、#百分比堆积数据点折线图；68、#复合饼图；69、#分离型饼图；70、#三维分离型饼图；71、#复合柱饼图；72、#平滑线散点图；73、#无数据点平滑线散点图；74、#折线散点图；75、#无数据点折线散点图；76、#堆积面积图；77、#百分比堆积面积图；78、#三维堆积面积图；79、#三维百分比堆积面积图；80、#分离型圆环图；81、#数据点雷达图；82、#填充雷达图；92、#簇状柱形圆柱图；93、#堆积柱形圆柱图；94、#百分比堆积柱形圆柱图；95、#百分比堆积条形圆柱图；96、#堆积条形圆柱图；97、#百分比堆积条形圆柱图；98、#三维柱形圆柱图；99、#簇状柱形圆锥图；100、#堆积柱形圆锥图；101、#百分比堆积柱形圆锥图；102、#簇状条形圆锥图；103、#堆积条形圆锥图；104、#百分比堆积条形圆锥图；105、#三维柱形圆锥图；106、#簇状柱形棱锥图；107、#堆积柱形棱锥图；108、#百分比堆积柱形棱锥图；109、#堆积条形棱锥图；111、#百分比堆积条形棱锥图；112、#三维柱形棱锥图；-4100、#三维柱形图；4、#折线图；-4101、#xl3DLine；5、#饼图；-4169、#散点图；-4098、#三维面积图；1、#面积图；-4120、#圆环图；-4151、#雷达图；"),
    edk::edk_unit_prop!("标题", "Title", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表标题"),
    edk::edk_unit_prop!("X轴标题", "XTitle", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表X轴标题"),
    edk::edk_unit_prop!("Y轴标题", "YTitle", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表Y轴标题"),
    edk::edk_unit_prop!("左", "LeftPos", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表在表格中的左坐标"),
    edk::edk_unit_prop!("顶", "TopPos", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表在表格中的顶坐标"),
    edk::edk_unit_prop!("宽", "WidthCount", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表在表格中的宽度"),
    edk::edk_unit_prop!("高", "HeightCount", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表在表格中的左坐标高度"),
    edk::edk_unit_prop!("绘制方式", "PlotBy", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置图表的绘制方式，该整数为以下常量值之一：1、#按行绘制；2、#按列绘制；"),
    edk::edk_unit_prop!("Y轴首", "YFirst", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置Y轴首位置,例如：\"A1\""),
    edk::edk_unit_prop!("Y轴尾", "YLast", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置Y轴尾位置,例如：\"A1\""),
    edk::edk_unit_prop!("X轴首", "XFirst", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置X轴首位置,例如：\"A1\""),
    edk::edk_unit_prop!("X轴尾", "XLast", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置X轴尾位置,例如：\"A1\""),
];

unsafe extern "system" fn create_unit(
    _all_data: *mut Byte,
    _all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    crate::runtime::create_unit_window(
        crate::runtime::UnitKind::ExcelCharts,
        style,
        parent_wnd,
        id,
        x,
        y,
        cx,
        cy,
        win_form_id,
        unit_id,
        in_design_mode,
    )
}

unsafe extern "system" fn get_all_property_data(_h_unit: HUnit) -> Handle {
    core::ptr::null_mut()
}

unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = core::ptr::null_mut();
    }
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &mut *state {
        crate::runtime::UnitState::ExcelCharts(c) => c.set_property(property_index, property_value),
        _ => 0,
    }
}

unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &*state {
        crate::runtime::UnitState::ExcelCharts(c) => c.get_property(property_index, property_value),
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eexcel2000,
    eg = ExcelCharts,
    |id| {
        match id {
            InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
            InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
            InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
            InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
            _ => None,
        }
    }
}

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("Excel图表"),
    eg_name: edk::cstr!("ExcelCharts"),
    explain: edk::cstr!("本对象用来生成Excel中的图表"),
    cmd_count: 5,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 2000,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 21,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
