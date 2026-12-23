//! 数据类型 0「Word程序」 (WordApp)

use edk::abi::*;

static CMDS_INDEX: [i32; 5] = [0, 1, 2, 3, 4];

static PROPERTIES: [UnitProperty; 21] = edk::edk_host_public_props![
    edk::edk_unit_prop!("左", "LeftPos", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Word程序窗口的左坐标"),
    edk::edk_unit_prop!("顶", "TopPos", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Word程序窗口的顶坐标"),
    edk::edk_unit_prop!("宽", "WidthCount", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Word程序窗口的宽度"),
    edk::edk_unit_prop!("高", "HeightCouont", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "以磅为单位返回或设置Word程序窗口的高度"),
    edk::edk_unit_prop!("窗口标题", "WindowTitle", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "Word程序窗口的标题"),
    edk::edk_unit_prop!("窗口状态", "WindowState", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "Word程序窗口的状态，为以下常量之一：0、#正常；1、#最大化；2、最小化；"),
    edk::edk_unit_prop!("显示", "Display", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "Word程序窗口的可见，相当于可视(Visible)"),
    edk::edk_unit_prop!("版本", "Version", PropertyKind::TEXT, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "Word程序的版本"),
    edk::edk_unit_prop!("打印机", "ActivaPrinter", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "活动打印机名称"),
    edk::edk_unit_prop!("全屏显示", "DisplayFullScreen", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "窗口的全屏显示"),
    edk::edk_unit_prop!("显示比例", "Zoom", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "显示对象大小的变化范围,100为正常,200为2倍大小"),
    edk::edk_unit_prop!("网格线", "GridLines", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "如果此值为真，则 Microsoft Word 将显示文档网格"),
    edk::edk_unit_prop!("是否已创建", "IsCreate", PropertyKind::BOOL, PropertyState(PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "检查本对象是否已经创建"),
];

static EVENTS: [EventInfo2; 6] = [
    edk::edk_event2!("文档即将关闭", "该事件在打开的文档关闭之前发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("要关闭的文档对象", "提供Word的Document对象，与3.7版的\"对象\"兼容", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "如果事件处理程序将该参数设为 真，则过程完成后文档不会关闭", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("文档即将打印", "该事件在打开的文档打印之前发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("要打印的文档对象", "提供Word的Document对象,与3.7版的\"对象\"兼容", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "如果事件处理程序将该参数设为真，则过程完成后文档不会打印", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("文档即将保存", "该事件在打开的文档保存之前发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("要保存的文档对象", "提供Word的Document对象,与3.7版的\"对象\"兼容", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "如果事件处理程序将该参数设为真，则过程完成后文档不会保存", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("文档打开", "该事件在文档打开时发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("打开的文档对象", "提供Word的Document对象,与3.7版的\"对象\"兼容", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("新文档", "该事件在创建新文档时发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("新建的文档对象", "提供Word的Document对象,与3.7版的\"对象\"兼容", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("退出", "该事件在用户退出 Word 时发生"),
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
        crate::runtime::UnitKind::WordApp,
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
        crate::runtime::UnitState::WordApp(app) => app.set_property(property_index, property_value),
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
        crate::runtime::UnitState::WordApp(app) => app.get_property(property_index, property_value),
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eword2000,
    eg = WordApp,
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
    name: edk::cstr!("Word程序"),
    eg_name: edk::cstr!("WordApp"),
    explain: edk::cstr!("本对象用来创建并操作Word程序"),
    cmd_count: 5,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 3000,
    event_count: 6,
    event_begin: EVENTS.as_ptr(),
    property_count: 21,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
