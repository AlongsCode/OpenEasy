//! 数据类型 0「PPT程序」 (PPTApp)

use edk::abi::*;

static CMDS_INDEX: [i32; 5] = [0, 1, 2, 3, 4];

static PROPERTIES: [UnitProperty; 18] = edk::edk_host_public_props![
    edk::edk_unit_prop!("左", "LeftPos", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口的左坐标"),
    edk::edk_unit_prop!("顶", "TopPos", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口的顶坐标"),
    edk::edk_unit_prop!("宽", "WidthSize", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口的宽度"),
    edk::edk_unit_prop!("高", "HeightSize", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口的高度"),
    edk::edk_unit_prop!("标题", "Title", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口的标题"),
    edk::edk_unit_prop!("位置", "WindowState", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "窗口的位置状态，为以下常量之一：1、#正常；2、#最小化；3、#最大化"),
    edk::edk_unit_prop!("显示", "Display", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序窗口是否可见"),
    edk::edk_unit_prop!("版本", "Version", PropertyKind::TEXT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "PPT程序的版本"),
    edk::edk_unit_prop!("显示比例", "Zoom", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "显示对象大小的变化范围，100表示100%,50表示50%"),
    edk::edk_unit_prop!("是否已创建", "IsCreated", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "判断PPT程序是否已创建"),
];

static EVENTS: [EventInfo2; 15] = [
    edk::edk_event2!("新文稿", "在新建一个演示文稿后随即发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("文稿被关闭", "一旦关闭任意打开的演示文稿即发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("新建幻灯片", "当在任意打开的演示文稿中新建幻灯片时将发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("幻灯片对象", "PowerPoint提供的Slide对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("文稿被打开", "打开已有演示文稿时即发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("文稿被打印", "打印演示文稿前发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("文稿被保存", "保存任意打开的演示文稿前将发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("开始放映", "当启动一个幻灯片放映时将发生此事件。Microsoft PowerPoint 会创建幻灯片放映窗口并将其传递给此事件。如果从某个幻灯片放映切换到另一个幻灯片放映，那么此时第二个幻灯片放映再次显示时，该事件将不会发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("播放窗对象", "PowerPoint提供的SlideShowWindow对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("结束放映", "在幻灯片放映结束后发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("动画执行前", "一旦鼠标单击或定时动画启动即发生此事件，但此事件在动画对象可见前发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("播放窗对象", "PowerPoint提供的SlideShowWindow对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("下一幻灯片", "一旦切换到下一张幻灯片即发生此事件。对于第一张幻灯片，此事件会在 SlideShowBegin 事件之后发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("播放窗对象", "PowerPoint提供的SlideShowWindow对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("窗口被激活", "当激活某个应用程序窗口或任意文档窗口时发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("文档窗对象", "PowerPoint提供的DocumentWindow对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("双击前", "当双击下表列出的视图中的项目时发生此事件，形状/幻灯片/幻灯片图像", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("选择区对象", "PowerPoint提供的Selection对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "当此事件发生时，为\"假\"。如果事件过程将此参数设置为\"真\"，则当此过程完成后，默认的双击动作将不会执行", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("右键单击前", "当用鼠标右键单击某个形状、幻灯片、备注页或某些文本时将发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("选择区对象", "PowerPoint提供的Selection对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("取消", "当此事件发生时，为\"假\"。如果事件过程将此参数设置为\"真\"，则当此过程完成后，默认的右键单击动作将不会执行", EventArgState::BY_REF, SDT_BOOL),
    ], SDT_NULL),
    edk::edk_event2!("窗口取消激活", "当应用程序窗口或任意文档窗口变为非激活状态时发生此事件", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("文稿对象", "PowerPoint提供的Presentation对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
        edk::edk_event_arg2!("文档窗对象", "PowerPoint提供的DocumentWindow对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
    ], SDT_NULL),
    edk::edk_event2!("选择区被改变", "当活动文档窗口中选定的文本、形状或幻灯片发生变化时（无论通过用户界面或通过代码），此事件将发生", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("选择区对象", "PowerPoint提供的Selection对象，与3.7版的对象兼容，可组合操作", EventArgState::NONE, 0x00010030u32),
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
        crate::runtime::UnitKind::PptApp,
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
        crate::runtime::UnitState::PptApp(app) => app.set_property(property_index, property_value),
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
        crate::runtime::UnitState::PptApp(app) => app.get_property(property_index, property_value),
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eppt2000,
    eg = PPTApp,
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
    name: edk::cstr!("PPT程序"),
    eg_name: edk::cstr!("PPTApp"),
    explain: edk::cstr!("本对象用来创建并操作PowerPoint程序"),
    cmd_count: 5,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 4000,
    event_count: 15,
    event_begin: EVENTS.as_ptr(),
    property_count: 18,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
