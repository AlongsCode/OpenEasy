//! 数据类型 50「无法载入的窗口组件」 (ErrorControl)
//! when a component's support library cannot be loaded (`WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER`,

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{self, w32};
#[cfg(windows)]
use crate::runtime::ui_host;

#[cfg(windows)]
pub(crate) const ERROR_CONTROL_KIND_TAG: u32 = 0x4B00_0032;

#[cfg(windows)]
struct ErrorControlState;

#[cfg(windows)]
unsafe fn error_control_msg_handler(
    _state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if msg == w32::WM_PRINTCLIENT && wparam != 0 {
        let mut rc = w32::RECT::default();
        w32::GetClientRect(hwnd, &mut rc);
        w32::FillRect(wparam as Handle, &rc, w32::GetSysColorBrush(w32::COLOR_BTNFACE));
        return Some(0);
    }
    None
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    _all_data: *mut Byte,
    _all_data_size: i32,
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
    ui_common::ensure_window_class_registered(
        "_EL_ErrorControl",
        w32::CS_DBLCLKS,
        ((w32::COLOR_BTNFACE + 1) as usize) as Handle,
    );
    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | w32::WS_BORDER;
    let hwnd = ui_common::create_window_utf8(
        0,
        "_EL_ErrorControl",
        "",
        style,
        x,
        y,
        cx,
        cy,
        parent_wnd,
        (id as usize) as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }
    let hunit = ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        ERROR_CONTROL_KIND_TAG,
        Box::new(ErrorControlState),
        Some(error_control_msg_handler),
        None,
        None,
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    _h_unit: HUnit,
    _index: i32,
    _value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    _h_unit: HUnit,
    _index: i32,
    _out: *mut UnitPropertyValue,
) -> Bool {
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(_h_unit: HUnit) -> Handle {
    ptr::null_mut()
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ErrorControl,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(50);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("无法载入的窗口组件"),
    eg_name: edk::cstr!("ErrorControl"),
    explain: edk::cstr!("本组件用做取代由于其所在支持库不能被载入而导致其自身不能被载入的窗口组件"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::HIDDEN.raw() | DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CONTAINER.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 1153,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 0,
    property_begin: core::ptr::null(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
