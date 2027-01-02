//! 数据类型 27「颜色选择器」 (ColorPicker) — Pure-Win32 `BS_OWNERDRAW` Button + `_EL_ColourPopup`

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod cp_w32;
#[cfg(windows)]
mod popup;
#[cfg(windows)]
mod unit;

#[cfg(windows)]
use unit::*;

static PROPERTIES: [UnitProperty; 10] = edk::edk_host_public_props![
    edk::edk_unit_prop!("颜色", "color", PropertyKind::COLOR_TRANS, PropertyState::OS_WINDOWS, "颜色数值为红绿蓝颜色值或“#透明”常量值"),
    edk::edk_unit_prop!("允许透明", "AllowTransparent", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定是否允许透明色"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("颜色被改变", ""),
];

/// Component kind tag for `颜色选择器` (type_id = 27).
#[cfg(windows)]
pub(crate) const COLOR_PICKER_KIND_TAG: u32 = 0x4B00_001B;

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ColorPicker,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_color_picker))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_color_picker,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_color_picker,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_color_picker,
                    ))
                }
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(27);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("颜色选择器"),
    eg_name: edk::cstr!("ColorPicker"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1025,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 10,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
