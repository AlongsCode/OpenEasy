//! 数据类型 2「PPT播放」 (PPTPlay)

use edk::abi::*;

static CMDS_INDEX: [i32; 15] = [33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47];

static PROPERTIES: [UnitProperty; 16] = edk::edk_host_public_props![
    edk::edk_unit_prop!("高级模式", "AdvanceMode", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指示幻灯片放映方式，使用枚举常量\"放映方式\""),
    edk::edk_unit_prop!("起始幻灯片", "StartingSlide", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映中第一个显示的幻灯片的索引"),
    edk::edk_unit_prop!("结束幻灯片", "EndingSlide", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映中最后显示的幻灯片的索引"),
    edk::edk_unit_prop!("循环放映", "LoopUntilStopped", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的幻灯片放映循环是否直到用户按 ESC 键"),
    edk::edk_unit_prop!("画笔颜色", "PointerColor", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "画笔的颜色,RGB格式"),
    edk::edk_unit_prop!("放映类型", "ShowType", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映的放映类型，使用枚举常量\"放映类型\""),
    edk::edk_unit_prop!("显示动画", "ShowWithAnimation", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映是否以预定的动画设置显示形状"),
    edk::edk_unit_prop!("旁白方式", "ShowWithNarration", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映是否以有旁白方式放映"),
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
        crate::runtime::UnitKind::PptPlay,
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
        crate::runtime::UnitState::PptPlay(play) => {
            play.set_property(property_index, property_value)
        }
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
        crate::runtime::UnitState::PptPlay(play) => {
            play.get_property(property_index, property_value)
        }
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eppt2000,
    eg = PPTPlay,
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
    name: edk::cstr!("PPT播放"),
    eg_name: edk::cstr!("PPTPlay"),
    explain: edk::cstr!("本对象用来操作PowerPoint播放相关对象：SlideShowSettings、SlideShowView、SlideShowWindow"),
    cmd_count: 15,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 4002,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 16,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
