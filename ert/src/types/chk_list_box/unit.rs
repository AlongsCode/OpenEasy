//! Win32 `ChkListBox` 单元创建与 EDK `ITF_*` 属性接口回调。

use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, PropWriter, ScopedHBitmap, ScopedHFont};
use crate::runtime::ui_host;
use crate::types::catch_ffi_panic;
use crate::types::list_box::{
    apply_lang_cnv_string_array, load_string_array_blob, save_string_array_blob, LBS_HASSTRINGS,
    LBS_MULTICOLUMN, LBS_NOINTEGRALHEIGHT, LBS_NOTIFY, LBS_OWNERDRAWFIXED, LBS_SORT,
    LBS_USETABSTOPS, LB_ADDSTRING, LB_GETCOUNT, LB_GETCURSEL, LB_SETCURSEL, LB_SETITEMDATA,
};

use super::props::ChkListBoxProps;
use super::state::{chk_list_box_msg_handler, ChkListBoxState, LoadImageW};
use super::KIND_TAG_CHK_LIST_BOX;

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
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    catch_ffi_panic(0, || {
        let mut props = ChkListBoxProps::default();
        if !props.load_raw(all_data, all_data_size) {
            return 0;
        }

        let mut style = dw_style
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS
            | LBS_NOTIFY
            | LBS_OWNERDRAWFIXED
            | LBS_HASSTRINGS
            | LBS_NOINTEGRALHEIGHT
            | LBS_USETABSTOPS;
        if props.sort == 1 {
            style |= LBS_SORT;
        }
        style |= if props.multiple_columns == 1 {
            w32::WS_HSCROLL | LBS_MULTICOLUMN
        } else {
            w32::WS_VSCROLL
        };

        let radio_glyphs = ScopedHBitmap::new(LoadImageW(
            ui_common::current_hmodule(),
            1038usize as *const u16,
            w32::IMAGE_BITMAP,
            0,
            0,
            w32::LR_DEFAULTCOLOR,
        ));

        let hwnd = ui_common::create_window_utf8(
            0,
            "ListBox",
            "",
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

        let mut state = Box::new(ChkListBoxState {
            hwnd,
            form_id: win_form_id,
            unit_id,
            in_design_mode: in_design_mode != 0,
            props,
            font_handle: ScopedHFont::default(),
            radio_glyphs,
            item_archive_cache: Vec::new(),
            states: Vec::new(),
        });
        state.apply_font();

        let val_count = state.props.values.len() / 4;
        for (i, item) in state.props.items.iter().enumerate() {
            let witem = edk::ui::to_wide_nul(item);
            let idx = w32::SendMessageW(hwnd, LB_ADDSTRING, 0, witem.as_ptr() as isize);
            if idx >= 0 && i < val_count {
                let mut bytes = [0u8; 4];
                bytes.copy_from_slice(&state.props.values[i * 4..i * 4 + 4]);
                let val = i32::from_le_bytes(bytes);
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val as isize);
            }
        }
        state.sync_states_size();

        let last = (state.props.items.len() as i32) - 1;
        state.props.current_selection = (-1).max(last.min(state.props.current_selection));
        w32::SendMessageW(
            hwnd,
            LB_SETCURSEL,
            (state.props.current_selection as isize) as usize,
            0,
        );
        ui_common::apply_control_border(hwnd, state.props.border);

        ui_host::register_native_unit(
            hwnd,
            parent_wnd,
            win_form_id,
            unit_id,
            in_design_mode != 0,
            KIND_TAG_CHK_LIST_BOX,
            state,
            Some(chk_list_box_msg_handler),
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
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let st = &mut *state_ptr;
        let hwnd = st.hwnd;
        let val = &*value;

        match index {
            0 => {
                st.props.border = val.int_val.clamp(0, 5);
                ui_common::apply_control_border(hwnd, st.props.border);
            }
            1 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                let chg = st.props.sort != nv;
                st.props.sort = nv;
                return if chg { 1 } else { 0 };
            }
            2 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                let chg = st.props.multiple_columns != nv;
                st.props.multiple_columns = nv;
                return if chg { 1 } else { 0 };
            }
            3 => {
                st.props.row_extra = val.int_val.clamp(0, 0x7FFF);
                st.update_item_height();
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            4 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.only_pick_one != nv {
                    st.props.only_pick_one = nv;
                    if st.props.only_pick_one == 1 {
                        for item_st in &mut st.states {
                            item_st.checked = false;
                        }
                    }
                    w32::InvalidateRect(hwnd, ptr::null(), 1);
                }
            }
            5 => {
                if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
            }
            6 => {
                let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                st.props.current_selection = (-1).max((cnt - 1).min(val.int_val));
                w32::SendMessageW(
                    hwnd,
                    LB_SETCURSEL,
                    (st.props.current_selection as isize) as usize,
                    0,
                );
            }
            7 => {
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
            8 => {
                if !ui_common::set_blob_from_prop(&mut st.props.values, val) {
                    return 0;
                }
                return 1;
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
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let st = &mut *state_ptr;
        let out = &mut *out_ptr;

        match index {
            0 => out.int_val = st.props.border,
            1 => out.bool_val = if st.props.sort != 0 { 1 } else { 0 },
            2 => out.bool_val = if st.props.multiple_columns != 0 { 1 } else { 0 },
            3 => out.int_val = st.props.row_extra,
            4 => out.bool_val = if st.props.only_pick_one != 0 { 1 } else { 0 },
            5 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            6 => {
                st.props.current_selection = w32::SendMessageW(st.hwnd, LB_GETCURSEL, 0, 0) as i32;
                out.int_val = st.props.current_selection;
            }
            7 => return save_string_array_blob(&st.props.items, &mut st.item_archive_cache, out),
            8 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.values.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.values.as_mut_ptr()
                    },
                    data_size: st.props.values.len() as i32,
                };
            }
            _ => return 0,
        }
        1
    })
}

pub(super) unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        let state_ptr =
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *const ChkListBoxState;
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
        let mut p = ChkListBoxProps::default();
        if !p.load_raw(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
