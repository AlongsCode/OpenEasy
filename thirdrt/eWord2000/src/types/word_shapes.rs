//! 数据类型 2「Word图形」 (WordShapes)

use edk::abi::*;

static CMDS_INDEX: [i32; 7] = [25, 26, 27, 28, 29, 30, 31];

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
        crate::runtime::UnitKind::WordShapes,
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
    _h_unit: HUnit,
    _property_index: i32,
    _property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = core::ptr::null_mut();
    }
    0
}

unsafe extern "system" fn get_property_data(
    _h_unit: HUnit,
    _property_index: i32,
    _property_value: *mut UnitPropertyValue,
) -> Bool {
    0
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eword2000,
    eg = WordShapes,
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
    name: edk::cstr!("Word图形"),
    eg_name: edk::cstr!("WordShapes"),
    explain: edk::cstr!("本对象提供了添加Word图形的相关功能"),
    cmd_count: 7,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 3001,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
