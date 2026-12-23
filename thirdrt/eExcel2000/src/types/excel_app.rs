//! 数据类型 0「Excel程序」 (ExcelApp)

use edk::abi::*;

static CMDS_INDEX: [i32; 6] = [0, 1, 2, 3, 4, 5];

static PROPERTIES: [UnitProperty; 23] = edk::edk_host_public_props![
    edk::edk_unit_prop!("左", "LeftPos", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Excel程序的左坐标"),
    edk::edk_unit_prop!("顶", "TopPos", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Excel程序的顶坐标"),
    edk::edk_unit_prop!("宽", "Width", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Excel程序的宽度"),
    edk::edk_unit_prop!("高", "以磅为单位返回或设置Excel程序的高度", PropertyKind::DOUBLE, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Excel程序的高度"),
    edk::edk_unit_prop!("标题", "Title", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "Excel窗口的标题"),
    edk::edk_unit_prop!("位置", "WindowState", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或者设置指定窗口的状态。该整数为以下常量值之一：-4137、#Excel窗最大化；-4140、#Excel窗最小化；-4143、#Excel窗正常"),
    edk::edk_unit_prop!("显示", "Display", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或者设置Excel程序窗口是否可见"),
    edk::edk_unit_prop!("允许事件", "EnableEvents", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或者设置Excel程序是否允许接收事件"),
    edk::edk_unit_prop!("版本", "Version", PropertyKind::TEXT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "返回Excel程序当前版本"),
    edk::edk_unit_prop!("打印机", "ActivePrinter", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置活动打印机的名称"),
    edk::edk_unit_prop!("全屏显示", "DisplayFullscreen", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置Excel程序是否是全屏显示模式"),
    edk::edk_unit_prop!("默认字体名", "DefaultFontName", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置Excel程序默认字体名"),
    edk::edk_unit_prop!("默认字体大小", "DefaultFontSize", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置Excel程序默认字体大小"),
    edk::edk_unit_prop!("显示比例", "Zoom", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以百分数的形式（100 表示正常大小，200 表示双倍大小，如此类推）返回或者设置窗口的显示大小"),
    edk::edk_unit_prop!("是否已创建", "IsCreate", PropertyKind::BOOL, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回Excel程序是否已被创建"),
];

static EVENTS: [EventInfo2; 9] = [
    edk::edk_event2!("工作簿打开", "当打开一个工作簿时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("工作簿激活", "当激活任一工作簿时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("工作簿取消激活", "当打开的工作簿由活动转为非活动状态时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("工作簿即将关闭", "当任一打开的工作簿要关闭时立即产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消关闭", "当事件产生时为假。如果该事件过程将本参数设为真，则该过程执行结束之后不关闭工作簿", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("工作簿即将保存", "在保存任一打开工作簿之前产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("另存为", "如果显示“另存为”对话框则为真", EventArgState::NONE, SDT_BOOL),
        edk::edk_event_arg2!("取消", "当事件产生时为假。如果该事件过程将本参数设为真，则该过程执行结束之后不保存工作簿", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("工作簿即将打印", "在打印任一打开的工作簿之前产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "当事件产生时为假。如果该事件过程将本参数设为真，则该过程执行结束之后不打印工作簿", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("建新表格", "在任何打开的工作簿中新建工作表时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("工作簿对象", "提供Excel的Workbook对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("表格对象", "提供Excel的Worksheet对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("表格激活", "当激活任何一张表时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("表格对象", "提供Excel的Worksheet对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("表格取消激活", "当任一工作表由活动状态转为非活动状态时产生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("表格对象", "提供Excel的Worksheet对象。与3.7版的\"对象\"兼容，可交互操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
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
        crate::runtime::UnitKind::ExcelApp,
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
        crate::runtime::UnitState::ExcelApp(app) => app.set_property(property_index, property_value),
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
        crate::runtime::UnitState::ExcelApp(app) => app.get_property(property_index, property_value),
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eexcel2000,
    eg = ExcelApp,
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
    name: edk::cstr!("Excel程序"),
    eg_name: edk::cstr!("ExcelApp"),
    explain: edk::cstr!("本对象用来创建并操作Excel程序"),
    cmd_count: 6,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 2001,
    event_count: 9,
    event_begin: EVENTS.as_ptr(),
    property_count: 23,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
