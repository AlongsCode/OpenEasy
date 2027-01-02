//! Win32 `ComboBox` 单元创建与 EDK `ITF_*` 属性接口回调。

use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, PropWriter, ScopedHBrush, ScopedHFont, CLR_DEFAULT};
use crate::runtime::ui_host;
use crate::types::catch_ffi_panic;
use crate::types::data_src::RecordBinding;
use crate::types::list_box::{
    apply_lang_cnv_string_array, load_string_array_blob, save_string_array_blob,
};

use super::props::ComboBoxProps;
use super::state::{combo_box_msg_handler, make_lparam, ComboBoxState};
use super::{
    CBS_AUTOHSCROLL, CBS_DROPDOWN, CBS_DROPDOWNLIST, CBS_SIMPLE, CBS_SORT, CB_ADDSTRING, CB_ERR,
    CB_GETCOUNT, CB_GETCURSEL, CB_GETEDITSEL, CB_GETITEMHEIGHT, CB_LIMITTEXT, CB_SETCURSEL,
    CB_SETEDITSEL, CB_SETITEMDATA, CB_SETITEMHEIGHT, KIND_TAG_COMBO_BOX,
};

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    mut cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    catch_ffi_panic(0, || {
        let mut props = ComboBoxProps::default();
        if !props.load_raw(all_data, all_data_size) {
            return 0;
        }

        let cb_type = match props.cb_type {
            0 => CBS_SIMPLE,
            1 => CBS_DROPDOWN,
            _ => CBS_DROPDOWNLIST,
        };
        let mut style = dw_style
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS
            | w32::WS_VSCROLL
            | CBS_AUTOHSCROLL
            | cb_type;
        if props.sorted == 1 {
            style |= CBS_SORT;
        }
        if cb_type != CBS_SIMPLE {
            cy = cy.max(160);
        }

        let mut state = Box::new(ComboBoxState {
            hwnd: ptr::null_mut(),
            form_id: win_form_id,
            unit_id,
            in_design_mode: in_design_mode != 0,
            refreshing_source: false,
            props,
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            items_archive_cache: Vec::new(),
            text_cache: Vec::new(),
            sel_text_cache: Vec::new(),
            binding: RecordBinding::default(),
            source_cache: Vec::new(),
            column_cache: Vec::new(),
        });
        state.rebuild_back_brush();

        let hwnd = ui_common::create_window_utf8(
            0,
            "ComboBox",
            &state.props.text,
            style,
            x,
            y,
            cx,
            cy,
            parent_wnd,
            id as usize as Handle,
        );
        if hwnd.is_null() {
            return 0;
        }
        state.hwnd = hwnd;
        state.apply_font();

        let base_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
        if base_h != CB_ERR {
            let h_val = 1.max((base_h as i32) + state.props.line_spacing);
            w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
        }
        w32::SendMessageW(hwnd, CB_LIMITTEXT, 0.max(state.props.max_length) as usize, 0);

        let val_count = state.props.item_values.len() / 4;
        for (i, item) in state.props.items.iter().enumerate() {
            let witem = edk::ui::to_wide_nul(item);
            let idx = w32::SendMessageW(hwnd, CB_ADDSTRING, 0, witem.as_ptr() as isize);
            if idx >= 0 && i < val_count {
                let mut bytes = [0u8; 4];
                bytes.copy_from_slice(&state.props.item_values[i * 4..i * 4 + 4]);
                let val = i32::from_le_bytes(bytes);
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val as isize);
            }
        }

        let last = (state.props.items.len() as i32) - 1;
        state.props.current = (-1).max(last.min(state.props.current));
        w32::SendMessageW(hwnd, CB_SETCURSEL, (state.props.current as isize) as usize, 0);

        if state.props.cb_type != 2 {
            edk::ui::win32::set_window_text_utf8(hwnd, &state.props.text);
            state.apply_selection();
        }

        state.binding =
            RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
        ui_host::register_native_unit(
            hwnd,
            parent_wnd,
            win_form_id,
            unit_id,
            in_design_mode != 0,
            KIND_TAG_COMBO_BOX,
            state,
            Some(combo_box_msg_handler),
            None,
            None,
        )
    })
}

pub(super) unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if value.is_null() {
            return 0;
        }
        let state_ptr =
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *mut ComboBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let st = &mut *state_ptr;
        let hwnd = st.hwnd;
        let val = &*value;

        match index {
            0 => {
                let nt = val.int_val.clamp(0, 2);
                if nt == st.props.cb_type {
                    return 0;
                }
                st.props.cb_type = nt;
                if nt == 0 && st.props.background == 0x00FF_FFFF {
                    st.props.background = CLR_DEFAULT;
                } else if nt != 0 && st.props.background == CLR_DEFAULT {
                    st.props.background = 0x00FF_FFFF;
                }
                return 1;
            }
            1 => {
                st.props.text = ui_common::cstr_to_string(val.text);
                if st.props.cb_type != 2 {
                    let txt = st.props.text.clone();
                    edk::ui::win32::set_window_text_utf8(hwnd, &txt);
                }
            }
            2 => {
                st.props.max_length = val.int_val.clamp(0, 0x7FFF);
                if st.props.cb_type != 2 {
                    w32::SendMessageW(hwnd, CB_LIMITTEXT, st.props.max_length as usize, 0);
                }
            }
            3 | 4 => {
                if val.int_val == -1 {
                    let wlen = if st.props.cb_type != 2 {
                        edk::ui::win32::get_window_text_utf8(hwnd)
                            .encode_utf16()
                            .count() as i32
                    } else {
                        0
                    };
                    st.props.sel_start = if index == 3 { wlen } else { 0 };
                    st.props.sel_length = if index == 4 { wlen } else { 0 };
                } else if index == 3 {
                    st.props.sel_start = 0.max(val.int_val);
                } else {
                    st.props.sel_length = 0.max(val.int_val);
                }
                st.apply_selection();
            }
            5 => {
                if st.props.cb_type != 2 {
                    let mut s = 0u32;
                    let mut e = 0u32;
                    let r = w32::SendMessageW(
                        hwnd,
                        CB_GETEDITSEL,
                        (&mut s as *mut u32) as usize,
                        (&mut e as *mut u32) as isize,
                    );
                    if r != CB_ERR {
                        let wcur: Vec<u16> = edk::ui::win32::get_window_text_utf8(hwnd)
                            .encode_utf16()
                            .collect();
                        let start = (s as usize).min(wcur.len());
                        let end = (e as usize).min(wcur.len());
                        let rep_str = ui_common::cstr_to_string(val.text);
                        let wrep: Vec<u16> = rep_str.encode_utf16().collect();
                        let mut wnew = Vec::with_capacity(wcur.len() + wrep.len());
                        wnew.extend_from_slice(&wcur[..start]);
                        wnew.extend_from_slice(&wrep);
                        if end >= start {
                            wnew.extend_from_slice(&wcur[end..]);
                        }
                        st.props.text = edk::ui::from_wide(&wnew);
                        let new_text = st.props.text.clone();
                        edk::ui::win32::set_window_text_utf8(hwnd, &new_text);
                        let caret = (start + wrep.len()) as i32;
                        w32::SendMessageW(hwnd, CB_SETEDITSEL, 0, make_lparam(caret, caret));
                    }
                }
            }
            6 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.sorted == nv {
                    return 0;
                }
                st.props.sorted = nv;
                return 1;
            }
            7 => {
                let cur_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
                let base = if cur_h != CB_ERR {
                    (cur_h as i32) - st.props.line_spacing
                } else {
                    14
                };
                st.props.line_spacing = val.int_val.clamp(0, 0x7FFF);
                let h_val = 1.max(base + st.props.line_spacing);
                w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            8 => {
                st.props.foreground = val.color;
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            9 => {
                st.props.background = val.color;
                st.rebuild_back_brush();
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            10 => {
                if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                let cur_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
                let base = if cur_h != CB_ERR {
                    (cur_h as i32) - st.props.line_spacing
                } else {
                    14
                };
                w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, 1.max(base) as isize);
                st.apply_font();
                let new_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
                if new_h != CB_ERR {
                    let h_val = 1.max((new_h as i32) + st.props.line_spacing);
                    w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
                }
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            11 => {
                let cnt = w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32;
                st.props.current = (-1).max(val.int_val.min(cnt - 1));
                w32::SendMessageW(hwnd, CB_SETCURSEL, (st.props.current as isize) as usize, 0);
            }
            12 => {
                if !load_string_array_blob(
                    &mut st.props.items,
                    val.data.data as *const u8,
                    val.data.data_size,
                    false,
                ) {
                    return 0;
                }
                return 1;
            }
            13 => {
                if !ui_common::set_blob_from_prop(&mut st.props.item_values, val) {
                    return 0;
                }
                return 1;
            }
            14 => {
                st.props.source = ui_common::cstr_to_string(val.text);
                st.binding.set_source(&st.props.source);
            }
            15 => {
                st.props.column = ui_common::cstr_to_string(val.text);
                st.binding.refresh();
            }
            16 => {
                st.props.remove_duplicates = if val.bool_val != 0 { 1 } else { 0 };
                st.binding.refresh();
            }
            _ => return 0,
        }
        0
    })
}

pub(super) unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    index: i32,
    out_ptr: *mut UnitPropertyValue,
) -> Bool {
    catch_ffi_panic(0, || {
        if out_ptr.is_null() {
            return 0;
        }
        let state_ptr =
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *mut ComboBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let st = &mut *state_ptr;
        let out = &mut *out_ptr;

        match index {
            0 => out.int_val = st.props.cb_type,
            1 => {
                if !st.in_design_mode {
                    st.props.text = edk::ui::win32::get_window_text_utf8(st.hwnd);
                }
                out.text = ui_common::write_cstring_cache(&mut st.text_cache, &st.props.text);
            }
            2 => out.int_val = st.props.max_length,
            3 | 4 => {
                if st.in_design_mode {
                    out.int_val = if index == 3 {
                        st.props.sel_start
                    } else {
                        st.props.sel_length
                    };
                } else {
                    let mut s = 0u32;
                    let mut e = 0u32;
                    let r = w32::SendMessageW(
                        st.hwnd,
                        CB_GETEDITSEL,
                        (&mut s as *mut u32) as usize,
                        (&mut e as *mut u32) as isize,
                    );
                    if r == CB_ERR {
                        out.int_val = 0;
                    } else if index == 3 {
                        out.int_val = s as i32;
                    } else {
                        out.int_val = e.saturating_sub(s) as i32;
                    }
                }
            }
            5 => {
                let mut sel_text = String::new();
                let mut s = 0u32;
                let mut e = 0u32;
                let r = w32::SendMessageW(
                    st.hwnd,
                    CB_GETEDITSEL,
                    (&mut s as *mut u32) as usize,
                    (&mut e as *mut u32) as isize,
                );
                if r != CB_ERR && e > s {
                    let wcur: Vec<u16> = edk::ui::win32::get_window_text_utf8(st.hwnd)
                        .encode_utf16()
                        .collect();
                    let start = (s as usize).min(wcur.len());
                    let end = (e as usize).min(wcur.len());
                    if end > start {
                        sel_text = edk::ui::from_wide(&wcur[start..end]);
                    }
                }
                out.text = ui_common::write_cstring_cache(&mut st.sel_text_cache, &sel_text);
            }
            6 => out.bool_val = if st.props.sorted != 0 { 1 } else { 0 },
            7 => out.int_val = st.props.line_spacing,
            8 => out.color = st.props.foreground,
            9 => out.color = st.props.background,
            10 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            11 => {
                if !st.in_design_mode {
                    st.props.current = w32::SendMessageW(st.hwnd, CB_GETCURSEL, 0, 0) as i32;
                }
                out.int_val = st.props.current;
            }
            12 => return save_string_array_blob(&st.props.items, &mut st.items_archive_cache, out),
            13 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.item_values.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.item_values.as_mut_ptr()
                    },
                    data_size: st.props.item_values.len() as i32,
                };
            }
            14 => out.text = ui_common::write_cstring_cache(&mut st.source_cache, &st.props.source),
            15 => out.text = ui_common::write_cstring_cache(&mut st.column_cache, &st.props.column),
            16 => out.bool_val = if st.props.remove_duplicates != 0 { 1 } else { 0 },
            _ => return 0,
        }
        1
    })
}

pub(super) unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        let state_ptr =
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *const ComboBoxState;
        if state_ptr.is_null() {
            return ptr::null_mut();
        }
        let mut wr = PropWriter::new();
        (*state_ptr).props.save(&mut wr);
        wr.to_hglobal(None)
    })
}

pub(super) unsafe extern "system" fn lang_cnv(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = ComboBoxProps::default();
        if !p.load_raw(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        ui_common::apply_lang_cnv_string(&mut p.text, fn_cnv, param);
        ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
        ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
        ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
