use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, kind_tag, w32, PropWriter};
use crate::runtime::ui_host;
use crate::types::data_src::RecordBinding;

use super::props::{decode_first_bmp_codepoint, encode_bmp_codepoint_utf8, EditBoxProps};
use super::state::{
    adjust_spin_pos_raw, edit_msg_handler, edit_on_nc_destroy, edit_wants_dialog_key, EditBoxState,
    EM_SCROLLCARET,
};

// Unit Interface Callbacks

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_edit_box(
    p_all_data: *mut u8,
    n_all_data_size: i32,
    dw_style: u32,
    h_parent: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    dw_win_form_id: u32,
    dw_unit_id: u32,
    _h_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = EditBoxProps::default();
    if !props.load_raw(p_all_data, n_all_data_size) {
        return 0;
    }
    let v = props.values;
    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    if v[5] == 0 {
        style |= w32::ES_NOHIDESEL;
    }
    if v[7] == 1 {
        style |= w32::ES_MULTILINE | w32::ES_AUTOVSCROLL | w32::ES_WANTRETURN;
        if v[8] == 1 || v[8] == 3 {
            style |= w32::WS_HSCROLL | w32::ES_AUTOHSCROLL;
        }
        if v[8] == 2 || v[8] == 3 {
            style |= w32::WS_VSCROLL;
        }
    } else {
        style |= w32::ES_AUTOHSCROLL;
    }
    if v[9] == 1 {
        style |= w32::ES_CENTER;
    } else if v[9] == 2 {
        style |= w32::ES_RIGHT;
    }
    if v[10] == 1 {
        style |= w32::ES_READONLY;
    } else if v[10] == 2 {
        style |= w32::ES_PASSWORD;
    }
    if v[12] == 1 {
        style |= w32::ES_LOWERCASE;
    } else if v[12] == 2 {
        style |= w32::ES_UPPERCASE;
    }

    let in_design = bl_in_design_mode != 0;
    let mut state = Box::new(EditBoxState::new(dw_win_form_id, dw_unit_id, in_design, props));
    state.rebuild_back_brush();

    let hwnd = ui_common::create_window_utf8(
        0,
        "Edit",
        &state.props.text,
        style,
        x,
        y,
        cx,
        cy,
        h_parent,
        u_id as usize as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }
    state.hwnd = hwnd;
    state.binding = RecordBinding::new(hwnd, dw_win_form_id, in_design, &state.props.source);
    state.apply_font();

    let _ = w32::SendMessageW(hwnd, w32::EM_LIMITTEXT, v[6] as usize, 0);
    if v[10] == 2 {
        let _ = w32::SendMessageW(
            hwnd,
            w32::EM_SETPASSWORDCHAR,
            state.props.password_char as usize,
            0,
        );
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent,
        dw_win_form_id,
        dw_unit_id,
        in_design,
        kind_tag::EDIT_BOX,
        state,
        Some(edit_msg_handler),
        Some(edit_wants_dialog_key),
        Some(edit_on_nc_destroy),
    );
    if hunit == 0 {
        let _ = w32::DestroyWindow(hwnd);
        return 0;
    }

    let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag::EDIT_BOX) as *mut EditBoxState;
    if !state_ptr.is_null() {
        EditBoxState::attach_spin_buddy(state_ptr, h_parent, u_id, x, y, cx, cy, style);
        let _ = w32::SendMessageW(
            hwnd,
            w32::EM_SETSEL,
            v[16] as usize,
            (v[16].wrapping_add(v[17])) as isize,
        );
        let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
        ui_common::apply_control_border(hwnd, v[1] as i32);
        adjust_spin_pos_raw(state_ptr);
    }
    hunit
}

pub(super) unsafe extern "system" fn property_update_ui_edit_box(
    hunit: HUnit,
    index: i32,
) -> Bool {
    ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
        let v = s.props.values;
        let enabled = match index {
            8 => v[7] == 1,                 // 滚动条 (multiline only)
            11 => v[10] == 2,               // 密码遮盖字符 (password mode only)
            13 => v[7] == 0,                // 调节器方式 (single-line only)
            14 | 15 => v[7] == 0 && v[13] == 1, // 调节器底/上限值
            _ => true,
        };
        if enabled { 1 } else { 0 }
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn get_property_data_edit_box(
    hunit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() || !(0..=20).contains(&index) {
        return 0;
    }
    ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
        match index {
            0 => {
                if !s.in_design_mode {
                    s.sync_text_from_hwnd();
                }
                (*out).text = ui_common::write_cstring_cache(&mut s.text_cache, &s.props.text);
            }
            4 => {
                (*out).data = UnitPropertyBinary {
                    data: if s.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        s.props.font.as_mut_ptr()
                    },
                    data_size: s.props.font.len() as i32,
                };
            }
            11 => {
                (*out).text =
                    encode_bmp_codepoint_utf8(s.props.password_char, &mut s.pwd_cache);
            }
            16 | 17 if !s.in_design_mode => {
                let (mut first, mut last): (u32, u32) = (0, 0);
                if !s.hwnd.is_null() && w32::IsWindow(s.hwnd) != 0 {
                    let _ = w32::SendMessageW(
                        s.hwnd,
                        w32::EM_GETSEL,
                        (&mut first as *mut u32) as usize,
                        (&mut last as *mut u32) as isize,
                    );
                }
                (*out).int_val = if index == 16 {
                    first as i32
                } else {
                    last.saturating_sub(first) as i32
                };
            }
            18 => {
                let (mut first, mut last): (u32, u32) = (0, 0);
                let mut sel_str = String::new();
                if !s.hwnd.is_null() && w32::IsWindow(s.hwnd) != 0 {
                    let _ = w32::SendMessageW(
                        s.hwnd,
                        w32::EM_GETSEL,
                        (&mut first as *mut u32) as usize,
                        (&mut last as *mut u32) as isize,
                    );
                    if last > first {
                        let wlen = w32::GetWindowTextLengthW(s.hwnd);
                        if wlen > 0 {
                            let mut wbuf = vec![0u16; (wlen as usize) + 1];
                            let got =
                                w32::GetWindowTextW(s.hwnd, wbuf.as_mut_ptr(), wlen + 1);
                            if got > 0 && (first as usize) < (got as usize) {
                                let end = (last as usize).min(got as usize);
                                sel_str = edk::ui::from_wide(&wbuf[first as usize..end]);
                            }
                        }
                    }
                }
                (*out).text =
                    ui_common::write_cstring_cache(&mut s.selected_cache, &sel_str);
            }
            19 => {
                (*out).text =
                    ui_common::write_cstring_cache(&mut s.source_cache, &s.props.source);
            }
            20 => {
                (*out).text =
                    ui_common::write_cstring_cache(&mut s.column_cache, &s.props.column);
            }
            _ => {
                (*out).int_val = s.props.values[index as usize] as i32;
            }
        }
        1
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn notify_property_changed_edit_box(
    hunit: HUnit,
    index: i32,
    val: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if val.is_null() || !(0..=20).contains(&index) {
        return 0;
    }
    let state_ptr = ui_host::find_unit_state_ptr(hunit, kind_tag::EDIT_BOX) as *mut EditBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let prop_val = &*val;
    match index {
        0 => {
            let text = ui_common::cstr_to_string(prop_val.text);
            let (hwnd, in_design, form_id, unit_id) = {
                let s = &mut *state_ptr;
                s.props.text = text.clone();
                s.refreshing = true;
                (s.hwnd, s.in_design_mode, s.form_id, s.unit_id)
            };
            let _ = edk::ui::win32::set_window_text_utf8(hwnd, &text);
            (*state_ptr).refreshing = false;
            if !in_design {
                let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
            }
        }
        1 => {
            let border = prop_val.int_val.clamp(0, 5) as u32;
            let (hwnd, h_spin) = {
                let s = &mut *state_ptr;
                s.props.values[1] = border;
                (s.hwnd, s.spin_hwnd)
            };
            ui_common::apply_control_border(hwnd, border as i32);
            if !h_spin.is_null() && w32::IsWindow(h_spin) != 0 {
                ui_common::modify_ex_style(
                    h_spin,
                    w32::WS_EX_STATICEDGE,
                    if border < 2 || border == 3 {
                        w32::WS_EX_STATICEDGE
                    } else {
                        0
                    },
                    w32::SWP_FRAMECHANGED,
                );
                adjust_spin_pos_raw(state_ptr);
            }
        }
        2 => {
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.values[2] = prop_val.color;
                s.hwnd
            };
            if !hwnd.is_null() {
                let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
        }
        3 => {
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.values[3] = prop_val.color;
                s.rebuild_back_brush();
                s.hwnd
            };
            if !hwnd.is_null() {
                let _ = w32::RedrawWindow(
                    hwnd,
                    ptr::null(),
                    ptr::null_mut(),
                    w32::RDW_INVALIDATE | w32::RDW_ERASE | w32::RDW_FRAME,
                );
            }
        }
        4 => {
            let ok = {
                let s = &mut *state_ptr;
                ui_common::set_blob_from_prop(&mut s.props.font, prop_val)
            };
            if !ok {
                return 0;
            }
            (*state_ptr).apply_font();
        }
        5 | 7 | 8 | 9 | 12 | 13 => {
            let n = if index >= 8 {
                prop_val.int_val.clamp(0, if index == 8 { 3 } else { 2 }) as u32
            } else if prop_val.int_val != 0 {
                1
            } else {
                0
            };
            let s = &mut *state_ptr;
            let changed = s.props.values[index as usize] != n;
            s.props.values[index as usize] = n;
            return if changed && (index != 5 || !s.in_design_mode) {
                1
            } else {
                0
            };
        }
        6 => {
            let lim = prop_val.int_val.max(0) as u32;
            let hwnd = {
                let s = &mut *state_ptr;
                s.props.values[6] = lim;
                s.hwnd
            };
            if !hwnd.is_null() {
                let _ = w32::SendMessageW(hwnd, w32::EM_LIMITTEXT, lim as usize, 0);
            }
        }
        10 => {
            let mode = prop_val.int_val.clamp(0, 11) as u32;
            let (hwnd, pwd_ch) = {
                let s = &mut *state_ptr;
                s.props.values[10] = mode;
                (s.hwnd, s.props.password_char)
            };
            if !hwnd.is_null() {
                let _ = w32::SendMessageW(
                    hwnd,
                    w32::EM_SETREADONLY,
                    if mode == 1 { 1 } else { 0 },
                    0,
                );
                let _ = w32::SendMessageW(
                    hwnd,
                    w32::EM_SETPASSWORDCHAR,
                    if mode == 2 { pwd_ch as usize } else { 0 },
                    0,
                );
                let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
        }
        11 => {
            if !prop_val.text.is_null() {
                let text = ui_common::cstr_to_string(prop_val.text);
                let cp = decode_first_bmp_codepoint(&text);
                let (hwnd, mode) = {
                    let s = &mut *state_ptr;
                    s.props.password_char = cp;
                    (s.hwnd, s.props.values[10])
                };
                if mode == 2 && !hwnd.is_null() {
                    let _ = w32::SendMessageW(hwnd, w32::EM_SETPASSWORDCHAR, cp as usize, 0);
                    let _ = w32::InvalidateRect(hwnd, ptr::null(), 1);
                }
            }
        }
        14 | 15 => {
            let s = &mut *state_ptr;
            s.props.values[index as usize] = prop_val.int_val as u32;
            s.sync_spin_range();
        }
        16 | 17 => {
            let (hwnd, in_design) = {
                let s = &*state_ptr;
                (s.hwnd, s.in_design_mode)
            };
            let wlen = if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                w32::GetWindowTextLengthW(hwnd).max(0) as u32
            } else {
                0
            };
            let (sel_start, sel_len) = if prop_val.int_val == -1 {
                let st = if index == 16 { wlen } else { 0 };
                let ln = if index == 17 { wlen } else { 0 };
                let s = &mut *state_ptr;
                s.props.values[16] = st;
                s.props.values[17] = ln;
                (st, ln)
            } else {
                if !in_design && !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let (mut first, mut last): (u32, u32) = (0, 0);
                    let _ = w32::SendMessageW(
                        hwnd,
                        w32::EM_GETSEL,
                        (&mut first as *mut u32) as usize,
                        (&mut last as *mut u32) as isize,
                    );
                    let s = &mut *state_ptr;
                    s.props.values[16] = first;
                    s.props.values[17] = last.saturating_sub(first);
                }
                let s = &mut *state_ptr;
                s.props.values[index as usize] = prop_val.int_val.max(0) as u32;
                (s.props.values[16], s.props.values[17])
            };
            if !hwnd.is_null() {
                let _ = w32::SendMessageW(
                    hwnd,
                    w32::EM_SETSEL,
                    sel_start as usize,
                    sel_start.wrapping_add(sel_len) as isize,
                );
                let _ = w32::SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
            }
        }
        18 => {
            let hwnd = (*state_ptr).hwnd;
            if !prop_val.text.is_null() && !hwnd.is_null() {
                let rep = ui_common::cstr_to_string(prop_val.text);
                let wide = edk::ui::to_wide_nul(&rep);
                let _ = w32::SendMessageW(
                    hwnd,
                    w32::EM_REPLACESEL,
                    0,
                    wide.as_ptr() as isize,
                );
            }
        }
        19 => {
            (*state_ptr).props.source = ui_common::cstr_to_string(prop_val.text);
            (*state_ptr).binding.set_source(&(*state_ptr).props.source);
        }
        20 => {
            (*state_ptr).props.column = ui_common::cstr_to_string(prop_val.text);
            (*state_ptr).binding.refresh();
        }
        _ => {}
    }
    0
}

pub(super) unsafe extern "system" fn get_all_property_data_edit_box(hunit: HUnit) -> Handle {
    ui_host::with_unit_state::<EditBoxState, Handle>(hunit, kind_tag::EDIT_BOX, |s| {
        if !s.in_design_mode {
            s.sync_text_from_hwnd();
        }
        let mut wr = PropWriter::new();
        s.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

pub(super) unsafe extern "system" fn is_need_this_key_edit_box(hunit: HUnit, key: u16) -> Bool {
    ui_host::with_unit_state::<EditBoxState, Bool>(hunit, kind_tag::EDIT_BOX, |s| {
        if (key as usize) == w32::VK_RETURN && s.props.values[7] == 1 {
            1
        } else {
            0
        }
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn lang_cnv_edit_box(
    p_all_data: *mut u8,
    pn_all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    n_param: isize,
) -> Handle {
    if pn_all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = EditBoxProps::default();
    if !p.load_raw(p_all_data, *pn_all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut p.text, fn_cnv, n_param);
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, n_param);
    ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, n_param);
    ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, n_param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *pn_all_data_size))
}
