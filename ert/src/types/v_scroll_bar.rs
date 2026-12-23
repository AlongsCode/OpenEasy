//! 数据类型 17「纵向滚动条」 (VScrollBar)
//! Reflected `WM_VSCROLL` -> `Event[0] 位置被改变`, exact `CPIVScrollBar v1` wire parity.

#[cfg(windows)]
use core::ffi::c_char;

use edk::abi::*;

#[cfg(windows)]
use crate::types::h_scroll_bar::{
    create_scroll_bar_unit, get_scroll_bar_all_property_data, get_scroll_bar_property_data,
    notify_scroll_bar_property_changed,
};

#[cfg(windows)]
const KIND_TAG_V_SCROLL_BAR: u32 = 0x4B00_0011;

static PROPERTIES: [UnitProperty; 14] = edk::edk_host_public_props![
    edk::edk_unit_prop!("最小位置", "MinPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最大位置", "MaxPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("页改变值", "PageChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户在滚动条的空隙处单击后滚动条位置的增减数值"),
    edk::edk_unit_prop!("行改变值", "LineChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户按下滚动条的上下箭头按钮后滚动条位置的增减数值"),
    edk::edk_unit_prop!("位置", "pos", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设定滚动条的现行位置"),
    edk::edk_unit_prop!("允许拖动跟踪", "AllowTrack", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性设定当用户拖动滚动条的位置盒的过程中是否产生位置改变事件"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("位置被改变", ""),
];

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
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
    create_scroll_bar_unit(
        KIND_TAG_V_SCROLL_BAR,
        true,
        all_data,
        all_data_size,
        dw_style,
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

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    notify_scroll_bar_property_changed(KIND_TAG_V_SCROLL_BAR, hunit, index, value, tip)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    get_scroll_bar_property_data(KIND_TAG_V_SCROLL_BAR, hunit, index, value)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    get_scroll_bar_all_property_data(KIND_TAG_V_SCROLL_BAR, hunit)
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = VScrollBar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(17);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("纵向滚动条"),
    eg_name: edk::cstr!("VScrollBar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::DEFAULT_NO_TAB_STOP.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1021,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 14,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
