//! 非可视 `_EL_SerialPort` 窗口消息分发与 EDK `ITF_*` 回调。

use core::ffi::{c_char, c_void};
use core::ptr;
use std::sync::Mutex;

use edk::abi::*;

use crate::runtime::ui_common::{
    cstr_to_string, fire_unit_event_full, w32, write_cstring_cache, PropWriter,
};
use crate::runtime::ui_host;
use crate::types::timer::{create_non_visual_hwnd, handle_non_visual_design_msg};

use super::props::SerialPortProps;
use super::ser_w32;
use super::state::{SerialPortState, WriteSlot, K_MSG_SERIAL_EVENT};
use super::SERIAL_PORT_KIND_TAG;

unsafe fn serial_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_raw as *mut SerialPortState);
    if !st.in_design_mode && msg == K_MSG_SERIAL_EVENT {
        let batch = {
            let mut g = st.pending_events.lock().unwrap_or_else(|e| e.into_inner());
            core::mem::take(&mut *g)
        };
        for item in batch {
            if w32::IsWindow(hwnd) == 0 {
                break;
            }
            if item.is_byte {
                let _ = fire_unit_event_full(st.form_id, st.unit_id, 1, &[item.value & 0xFF]);
            } else {
                let _ = fire_unit_event_full(st.form_id, st.unit_id, 0, &[item.value]);
            }
        }
        return Some(0);
    }
    if msg == w32::WM_DESTROY {
        st.close_port();
    }
    handle_non_visual_design_msg(st.in_design_mode, 1083, hwnd, msg, wparam)
}

unsafe fn serial_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_raw as *mut SerialPortState);
    st.close_port();
    st.hwnd = ptr::null_mut();
}

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_unit(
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
    crate::types::catch_ffi_panic(0, || {
        let mut props = SerialPortProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let design = in_design_mode != 0;
        let (hwnd, reflect_parent) =
            create_non_visual_hwnd("_EL_SerialPort", style, x, y, cx, cy, parent_wnd, id, design);
        if hwnd.is_null() {
            return 0;
        }

        let mut state = Box::new(SerialPortState {
            hwnd,
            form_id: win_form_id,
            unit_id,
            in_design_mode: design,
            props,
            cstr_cache: Vec::new(),
            port_handle: ser_w32::INVALID_HANDLE_VALUE,
            worker_thread: ptr::null_mut(),
            stop_event: ser_w32::CreateEventW(ptr::null_mut(), 1, 0, ptr::null()),
            write_event: ser_w32::CreateEventW(ptr::null_mut(), 0, 0, ptr::null()),
            write_done: ser_w32::CreateEventW(ptr::null_mut(), 0, 0, ptr::null()),
            io_event: ser_w32::CreateEventW(ptr::null_mut(), 1, 0, ptr::null()),
            write_slot: Mutex::new(WriteSlot {
                buf: Vec::new(),
                ok: false,
            }),
            pending_events: Mutex::new(Vec::new()),
        });
        if !design && state.props.auto_start != 0 {
            let _ = state.start_port();
        }

        let hunit = ui_host::register_native_unit(
            hwnd,
            reflect_parent,
            win_form_id,
            unit_id,
            design,
            SERIAL_PORT_KIND_TAG,
            state,
            Some(serial_msg_handler),
            None,
            Some(serial_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
        }
        hunit
    })
}

pub(super) unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = ptr::null_mut();
    }
    crate::types::catch_ffi_panic(0, || {
        if property_value.is_null() {
            return 0;
        }
        let val = &*property_value;
        let _ =
            ui_host::with_unit_state::<SerialPortState, ()>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
                let p = &mut st.props;
                match property_index {
                    0 => p.port = val.int_val.max(1),
                    1 => p.baud = val.int_val.max(0),
                    2 => p.databits = val.int_val,
                    3 => p.stopbits = val.int_val.clamp(1, 3),
                    4 => p.parity = if val.bool_val != 0 { 1 } else { 0 },
                    5 => p.event_char = cstr_to_string(val.text),
                    6 => p.wait_timeout = val.int_val.max(0),
                    7 => p.auto_start = if val.bool_val != 0 { 1 } else { 0 },
                    8 => p.parity_scheme = val.int_val.clamp(0, 4),
                    9 => p.flow_ctrl = val.int_val.clamp(0, 5),
                    10 => p.rts_flow_ctrl = val.int_val.clamp(0, 2),
                    11 => p.dtr_flow_ctrl = val.int_val.clamp(0, 2),
                    _ => {}
                }
            });
        0
    })
}

pub(super) unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if property_value.is_null() {
            return 0;
        }
        let out = &mut *property_value;
        ui_host::with_unit_state::<SerialPortState, Bool>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
            match property_index {
                0 => out.int_val = st.props.port,
                1 => out.int_val = st.props.baud,
                2 => out.int_val = st.props.databits,
                3 => out.int_val = st.props.stopbits,
                4 => out.bool_val = st.props.parity,
                5 => out.text = write_cstring_cache(&mut st.cstr_cache, &st.props.event_char),
                6 => out.int_val = st.props.wait_timeout,
                7 => out.bool_val = st.props.auto_start,
                8 => out.int_val = st.props.parity_scheme,
                9 => out.int_val = st.props.flow_ctrl,
                10 => out.int_val = st.props.rts_flow_ctrl,
                11 => out.int_val = st.props.dtr_flow_ctrl,
                _ => return 0,
            }
            1
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_all_property_data(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<SerialPortState, Handle>(h_unit, SERIAL_PORT_KIND_TAG, |st| {
            let mut wr = PropWriter::with_capacity(64 + st.props.event_char.len());
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}
