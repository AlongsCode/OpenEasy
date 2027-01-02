//! 数据类型 34「数据报」(UDP2, `type_id = 34 / 0x00010023`) — Win32 Winsock2 `WSAAsyncSelect` 实现。
//! 同时重导出网络与串口组件共用的 Winsock2 FFI、套接字辅助函数与异步数据报状态。

#[cfg(windows)]
use core::mem::transmute;

use edk::abi::*;

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case, clashing_extern_declarations)]
pub(crate) mod net_w32;
mod sock_helpers;
#[cfg(all(test, windows))]
mod tests;
#[cfg(windows)]
mod udp_state;

pub(crate) use sock_helpers::*;
#[cfg(windows)]
pub(crate) use udp_state::*;

static PROPERTIES: [UnitProperty; 9] = edk::edk_host_public_props![
    edk::edk_unit_prop!("端口", "port", PropertyKind::INT, PropertyState::OS_WINDOWS, "指定监听数据到达的端口号，可以是大于 0 小于 32767 的任何自定数值"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("数据到达", "当有数据到达后，会产生本事件。在本事件的处理子程序中调用“取回数据”方法即可取回本次所收到的数据"),
];

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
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
    create_udp_unit(
        UDP2_KIND_TAG,
        all_data,
        all_data_size,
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

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    notify_udp_prop_changed(h_unit, property_index, property_value, tip_text)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    get_udp_prop_data(h_unit, property_index, property_value)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    get_udp_all_prop_data(h_unit)
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = UDP2,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(34);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("数据报"),
    eg_name: edk::cstr!("UDP2"),
    explain: edk::cstr!("数据报是一种不可靠、小数据量的网络数据交互方式。如果传递的数据量过大，有可能会失败，最好不要超过 127 字节。如需要大数据量或者可靠数据传送方式，请使用基于连接的其它网络组件"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::HIDDEN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1080,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 9,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
