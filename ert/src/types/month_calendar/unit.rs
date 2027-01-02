//! 月历子类反射消息处理与 EDK `ITF_*` 组件回调。

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, create_window_utf8, ensure_common_controls,
    fire_unit_event_full, mark_reflected_handled, reflect_msg, resolve_back_color,
    set_blob_from_prop, w32, PropWriter,
};
use crate::runtime::ui_host;

use super::props::MonthCalendarProps;
use super::state::{mc_w32, systemtime_to_ole_date, MonthCalendarState};
use super::MONTH_CALENDAR_KIND_TAG;

unsafe fn month_calendar_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    _wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }
    if msg == reflect_msg(w32::WM_NOTIFY) {
        if lparam == 0 {
            return None;
        }
        let code = (*(lparam as *const w32::NMHDR)).code;
        if code == mc_w32::MCN_SELCHANGE {
            mark_reflected_handled(hwnd, msg);
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const MonthCalendarState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
            }
            return Some(0);
        }
        return None;
    }
    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
    }
    None
}

unsafe fn month_calendar_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut MonthCalendarState);
        st.hwnd = ptr::null_mut();
    }
}

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_month_calendar(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu_raw: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    crate::types::catch_ffi_panic(0, || {
        ensure_common_controls();

        let mut props = MonthCalendarProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }

        let in_design = bl_in_design_mode != 0;
        let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        if props.hide_today == 1 {
            style |= mc_w32::MCS_NOTODAY;
        }
        if props.hide_today_circle == 1 {
            style |= mc_w32::MCS_NOTODAYCIRCLE;
        }
        if props.week_numbers == 1 {
            style |= mc_w32::MCS_WEEKNUMBERS;
        }
        if props.multi_select == 1 {
            style |= mc_w32::MCS_MULTISELECT;
        }

        let hwnd = create_window_utf8(
            0,
            "SysMonthCal32",
            "",
            style,
            x,
            y,
            cx,
            cy,
            h_parent_raw,
            (u_id as usize) as Handle,
        );
        if hwnd.is_null() {
            return 0;
        }

        let mut state = Box::new(MonthCalendarState::new(
            props,
            win_form_id,
            unit_id,
            in_design,
        ));
        state.hwnd = hwnd;
        state.apply_font();
        w32::SendMessageW(
            hwnd,
            mc_w32::MCM_SETFIRSTDAYOFWEEK,
            0,
            state.props.first_day.clamp(0, 6) as isize,
        );
        w32::SendMessageW(
            hwnd,
            mc_w32::MCM_SETMONTHDELTA,
            state.props.scroll_months.clamp(0, 1200) as usize,
            0,
        );
        state.apply_today();
        state.apply_range();
        w32::SendMessageW(
            hwnd,
            mc_w32::MCM_SETMAXSELCOUNT,
            state.props.max_selection.max(1) as usize,
            0,
        );
        state.apply_selection_range();
        state.apply_colors();
        apply_control_border(hwnd, state.props.border);

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            in_design,
            MONTH_CALENDAR_KIND_TAG,
            state,
            Some(month_calendar_msg_handler),
            None,
            Some(month_calendar_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        hunit
    })
}

pub(super) unsafe extern "system" fn notify_property_changed_month_calendar(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    crate::types::catch_ffi_panic(0, || {
        if value.is_null() {
            return 0;
        }
        let val = &*value;
        ui_host::with_unit_state::<MonthCalendarState, Bool>(
            h_unit,
            MONTH_CALENDAR_KIND_TAG,
            |st| {
                match index {
                    0 | 1 | 3 | 8 => {
                        let nv = if val.bool_val != 0 { 1 } else { 0 };
                        let field = match index {
                            0 => &mut st.props.hide_today,
                            1 => &mut st.props.hide_today_circle,
                            3 => &mut st.props.week_numbers,
                            _ => &mut st.props.multi_select,
                        };
                        let chg = *field != nv;
                        *field = nv;
                        return if chg { 1 } else { 0 };
                    }
                    2 => {
                        st.props.first_day = val.int_val.clamp(0, 6);
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETFIRSTDAYOFWEEK,
                            0,
                            st.props.first_day as isize,
                        );
                    }
                    4 => {
                        st.props.scroll_months = val.int_val.clamp(0, 1200);
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETMONTHDELTA,
                            st.props.scroll_months as usize,
                            0,
                        );
                    }
                    5 => {
                        st.props.today = val.date_time;
                        st.apply_today();
                    }
                    6 => {
                        st.props.minimum = val.date_time;
                        st.apply_range();
                    }
                    7 => {
                        st.props.maximum = val.date_time;
                        st.apply_range();
                    }
                    9 => {
                        st.props.max_selection = val.int_val.max(1);
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETMAXSELCOUNT,
                            st.props.max_selection as usize,
                            0,
                        );
                        st.apply_selection_range();
                    }
                    10 => {
                        st.props.sel_start = val.date_time;
                        st.apply_selection_range();
                    }
                    11 => {
                        st.props.sel_end = val.date_time;
                        st.apply_selection_range();
                    }
                    12 => {
                        if !set_blob_from_prop(&mut st.props.font, val) {
                            return 0;
                        }
                        st.apply_font();
                    }
                    13 => {
                        st.props.text_color = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_TEXT,
                            (st.props.text_color & 0x00FF_FFFF) as isize,
                        );
                    }
                    14 => {
                        st.props.background = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_BACKGROUND,
                            resolve_back_color(st.props.background) as isize,
                        );
                    }
                    15 => {
                        st.props.month_background = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_MONTHBK,
                            resolve_back_color(st.props.month_background) as isize,
                        );
                    }
                    16 => {
                        st.props.title_text = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_TITLETEXT,
                            (st.props.title_text & 0x00FF_FFFF) as isize,
                        );
                    }
                    17 => {
                        st.props.title_background = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_TITLEBK,
                            resolve_back_color(st.props.title_background) as isize,
                        );
                    }
                    18 => {
                        st.props.trailing_text = val.color;
                        w32::SendMessageW(
                            st.hwnd,
                            mc_w32::MCM_SETCOLOR,
                            mc_w32::MCSC_TRAILINGTEXT,
                            (st.props.trailing_text & 0x00FF_FFFF) as isize,
                        );
                    }
                    19 => {
                        st.props.border = val.int_val.clamp(0, 5);
                        apply_control_border(st.hwnd, st.props.border);
                    }
                    _ => return 0,
                }
                0
            },
        )
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_property_data_month_calendar(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        let out_ref = &mut *out;
        ui_host::with_unit_state::<MonthCalendarState, Bool>(
            h_unit,
            MONTH_CALENDAR_KIND_TAG,
            |st| {
                match index {
                    0 => out_ref.bool_val = if st.props.hide_today != 0 { 1 } else { 0 },
                    1 => out_ref.bool_val = if st.props.hide_today_circle != 0 { 1 } else { 0 },
                    2 => out_ref.int_val = st.props.first_day,
                    3 => out_ref.bool_val = if st.props.week_numbers != 0 { 1 } else { 0 },
                    4 => out_ref.int_val = st.props.scroll_months,
                    5 => {
                        if st.in_design_mode {
                            out_ref.date_time = st.props.today;
                        } else {
                            let mut sys = mc_w32::SYSTEMTIME::default();
                            out_ref.date_time = if w32::SendMessageW(
                                st.hwnd,
                                mc_w32::MCM_GETTODAY,
                                0,
                                (&mut sys as *mut mc_w32::SYSTEMTIME) as isize,
                            ) != 0
                            {
                                systemtime_to_ole_date(&sys)
                            } else {
                                0.0
                            };
                        }
                    }
                    6 => out_ref.date_time = st.props.minimum,
                    7 => out_ref.date_time = st.props.maximum,
                    8 => out_ref.bool_val = if st.props.multi_select != 0 { 1 } else { 0 },
                    9 => out_ref.int_val = st.props.max_selection,
                    10 | 11 => {
                        if st.in_design_mode {
                            out_ref.date_time = if index == 10 {
                                st.props.sel_start
                            } else {
                                st.props.sel_end
                            };
                        } else if st.props.multi_select != 0 {
                            let mut rng = [mc_w32::SYSTEMTIME::default(); 2];
                            if w32::SendMessageW(
                                st.hwnd,
                                mc_w32::MCM_GETSELRANGE,
                                0,
                                rng.as_mut_ptr() as isize,
                            ) != 0
                            {
                                out_ref.date_time = systemtime_to_ole_date(if index == 10 {
                                    &rng[0]
                                } else {
                                    &rng[1]
                                });
                            } else {
                                out_ref.date_time = 0.0;
                            }
                        } else {
                            let mut sys = mc_w32::SYSTEMTIME::default();
                            out_ref.date_time = if w32::SendMessageW(
                                st.hwnd,
                                mc_w32::MCM_GETCURSEL,
                                0,
                                (&mut sys as *mut mc_w32::SYSTEMTIME) as isize,
                            ) != 0
                            {
                                systemtime_to_ole_date(&sys)
                            } else {
                                0.0
                            };
                        }
                    }
                    12 => {
                        out_ref.data = UnitPropertyBinary {
                            data: if st.props.font.is_empty() {
                                ptr::null_mut()
                            } else {
                                st.props.font.as_mut_ptr()
                            },
                            data_size: st.props.font.len() as i32,
                        };
                    }
                    13 => out_ref.color = st.props.text_color,
                    14 => out_ref.color = st.props.background,
                    15 => out_ref.color = st.props.month_background,
                    16 => out_ref.color = st.props.title_text,
                    17 => out_ref.color = st.props.title_background,
                    18 => out_ref.color = st.props.trailing_text,
                    19 => out_ref.int_val = st.props.border,
                    _ => return 0,
                }
                1
            },
        )
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_all_property_data_month_calendar(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<MonthCalendarState, Handle>(
            h_unit,
            MONTH_CALENDAR_KIND_TAG,
            |st| {
                let mut wr = PropWriter::with_capacity(128 + st.props.font.len());
                st.props.save(&mut wr);
                wr.to_hglobal(None)
            },
        )
        .unwrap_or(ptr::null_mut())
    })
}

pub(super) unsafe extern "system" fn lang_cnv_month_calendar(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = MonthCalendarProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        let mut wr = PropWriter::with_capacity(128 + p.font.len());
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
