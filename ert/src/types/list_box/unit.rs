//! Win32 `ListBox` 窗口状态、消息处理与 EDK `ITF_*` 回调实现。

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, PropWriter, ScopedHBrush, ScopedHFont};
use crate::runtime::ui_host;
use crate::types::catch_ffi_panic;
use crate::types::data_src::{self, RecordBinding};

use super::props::{
    apply_lang_cnv_string_array, load_string_array_blob, save_string_array_blob, ListBoxProps,
};
use super::{
    KIND_TAG_LIST_BOX, LBN_DBLCLK, LBN_SELCHANGE, LBS_EXTENDEDSEL, LBS_MULTICOLUMN,
    LBS_NOINTEGRALHEIGHT, LBS_NOTIFY, LBS_SORT, LBS_USETABSTOPS, LB_ADDSTRING, LB_ERR, LB_GETCOUNT,
    LB_GETCURSEL, LB_GETITEMHEIGHT, LB_RESETCONTENT, LB_SETCARETINDEX, LB_SETCURSEL,
    LB_SETITEMDATA, LB_SETITEMHEIGHT,
};

struct ListBoxState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    refreshing_source: bool,
    props: ListBoxProps,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    items_archive_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
}

impl ListBoxState {
    fn rebuild_back_brush(&mut self) {
        let clr = ui_common::resolve_back_color(self.props.background);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(clr) });
    }

    fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            w32::SendMessageW(self.hwnd, w32::WM_SETFONT, def_font as usize, 0);
        }
        let hf = ui_common::create_font_from_bytes(&self.props.font);
        self.font_handle.reset(hf);
        if self.font_handle.is_valid() {
            unsafe {
                w32::SendMessageW(self.hwnd, w32::WM_SETFONT, self.font_handle.get() as usize, 1);
            }
        }
    }
}

unsafe fn list_box_msg_handler(
    state_ptr: *mut c_void,
    _hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let st_raw = state_ptr as *mut ListBoxState;

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some((items, current)) = (*st_raw)
            .binding
            .items(&(*st_raw).props.column, (*st_raw).props.remove_duplicates != 0)
        {
            (*st_raw).refreshing_source = true;
            if items != (*st_raw).props.items {
                (*st_raw).props.item_values.clear();
                w32::SendMessageW(_hwnd, LB_RESETCONTENT, 0, 0);
                for item in &items {
                    let wide = edk::ui::to_wide_nul(item);
                    w32::SendMessageW(_hwnd, LB_ADDSTRING, 0, wide.as_ptr() as isize);
                }
                (*st_raw).props.items = items;
            }
            (*st_raw).props.current = current;
            if (*st_raw).props.multi_select == 1 {
                if current >= 0 {
                    w32::SendMessageW(_hwnd, LB_SETCARETINDEX, current as usize, 0);
                }
            } else {
                w32::SendMessageW(_hwnd, LB_SETCURSEL, current as usize, 0);
            }
            (*st_raw).refreshing_source = false;
        }
        return Some(0);
    }
    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if orig == w32::WM_COMMAND {
            let notify_code = edk::ui::win32::hiword(wparam);
            let (in_design, refreshing, form_id, unit_id) = {
                let s = &*st_raw;
                (s.in_design_mode, s.refreshing_source, s.form_id, s.unit_id)
            };
            if in_design {
                return None;
            }
            match notify_code {
                LBN_SELCHANGE => {
                    if !refreshing {
                        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                    }
                    return Some(0);
                }
                LBN_DBLCLK => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 1, &[]);
                    return Some(0);
                }
                _ => return None,
            }
        }
        if orig >= w32::WM_CTLCOLORMSGBOX && orig <= w32::WM_CTLCOLORSTATIC {
            let hdc = wparam as Handle;
            if hdc.is_null() {
                return None;
            }
            let (fg, bg, brush) = {
                let s = &*st_raw;
                (
                    s.props.foreground & 0x00FF_FFFF,
                    ui_common::resolve_back_color(s.props.background),
                    s.back_brush.get(),
                )
            };
            w32::SetTextColor(hdc, fg);
            w32::SetBkColor(hdc, bg);
            if !brush.is_null() {
                return Some(brush as isize);
            }
            return None;
        }
        return None;
    }

    if msg == 0x806F || msg == 0x8070 || msg == 0x8076 {
        return Some(0);
    }
    None
}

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
        let mut props = ListBoxProps::default();
        if !props.load_raw(all_data, all_data_size) {
            return 0;
        }

        let mut style = dw_style
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS
            | LBS_NOTIFY
            | LBS_USETABSTOPS
            | LBS_NOINTEGRALHEIGHT;
        if props.sorted == 1 && props.source.is_empty() {
            style |= LBS_SORT;
        }
        style |= if props.scroll_mode == 1 {
            w32::WS_HSCROLL | LBS_MULTICOLUMN
        } else {
            w32::WS_VSCROLL
        };
        if props.multi_select == 1 {
            style |= LBS_EXTENDEDSEL;
        }

        let mut state = Box::new(ListBoxState {
            hwnd: ptr::null_mut(),
            form_id: win_form_id,
            unit_id,
            in_design_mode: in_design_mode != 0,
            refreshing_source: false,
            props,
            font_handle: ScopedHFont::default(),
            back_brush: ScopedHBrush::default(),
            items_archive_cache: Vec::new(),
            binding: RecordBinding::default(),
            source_cache: Vec::new(),
            column_cache: Vec::new(),
        });
        state.rebuild_back_brush();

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
        state.hwnd = hwnd;
        state.apply_font();

        let base_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
        if base_h != LB_ERR {
            let h_val = 1.max((base_h as i32) + state.props.line_spacing);
            w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
        }

        let val_count = state.props.item_values.len() / 4;
        for (i, item) in state.props.items.iter().enumerate() {
            let witem = edk::ui::to_wide_nul(item);
            let idx = w32::SendMessageW(hwnd, LB_ADDSTRING, 0, witem.as_ptr() as isize);
            if idx >= 0 && i < val_count {
                let mut bytes = [0u8; 4];
                bytes.copy_from_slice(&state.props.item_values[i * 4..i * 4 + 4]);
                let val = i32::from_le_bytes(bytes);
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val as isize);
            }
        }

        let last = (state.props.items.len() as i32) - 1;
        state.props.current = (-1).max(last.min(state.props.current));
        if state.props.multi_select != 1 {
            w32::SendMessageW(hwnd, LB_SETCURSEL, (state.props.current as isize) as usize, 0);
        } else if last >= 0 {
            w32::SendMessageW(hwnd, LB_SETCARETINDEX, 0, 0);
        }
        ui_common::apply_control_border(hwnd, state.props.border);

        state.binding =
            RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
        ui_host::register_native_unit(
            hwnd,
            parent_wnd,
            win_form_id,
            unit_id,
            in_design_mode != 0,
            KIND_TAG_LIST_BOX,
            state,
            Some(list_box_msg_handler),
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
        let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *mut ListBoxState;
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
            1 | 2 | 7 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                let field = match index {
                    1 => &mut st.props.sorted,
                    2 => &mut st.props.scroll_mode,
                    _ => &mut st.props.multi_select,
                };
                if *field == nv {
                    return 0;
                }
                *field = nv;
                return 1;
            }
            3 => {
                let cur_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
                let base = if cur_h != LB_ERR {
                    (cur_h as i32) - st.props.line_spacing
                } else {
                    14
                };
                st.props.line_spacing = val.int_val.clamp(0, 0x7FFF);
                let h_val = 1.max(base + st.props.line_spacing);
                w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            4 => {
                st.props.foreground = val.color;
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            5 => {
                st.props.background = val.color;
                st.rebuild_back_brush();
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            6 => {
                if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                let cur_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
                let base = if cur_h != LB_ERR {
                    (cur_h as i32) - st.props.line_spacing
                } else {
                    14
                };
                w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, 1.max(base) as isize);
                st.apply_font();
                let new_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
                if new_h != LB_ERR {
                    let h_val = 1.max((new_h as i32) + st.props.line_spacing);
                    w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
                }
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
            8 => {
                let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                st.props.current = (-1).max(val.int_val.min(cnt - 1));
                if st.props.multi_select == 0 {
                    w32::SendMessageW(hwnd, LB_SETCURSEL, (st.props.current as isize) as usize, 0);
                }
            }
            9 => {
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
            10 => {
                if !ui_common::set_blob_from_prop(&mut st.props.item_values, val) {
                    return 0;
                }
                return 1;
            }
            11 => {
                st.props.source = ui_common::cstr_to_string(val.text);
                st.binding.set_source(&st.props.source);
            }
            12 => {
                st.props.column = ui_common::cstr_to_string(val.text);
                st.binding.refresh();
            }
            13 => {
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
        let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *mut ListBoxState;
        if state_ptr.is_null() {
            return 0;
        }
        let st = &mut *state_ptr;
        let out = &mut *out_ptr;

        match index {
            0 => out.int_val = st.props.border,
            1 => out.bool_val = if st.props.sorted != 0 { 1 } else { 0 },
            2 => out.bool_val = if st.props.scroll_mode != 0 { 1 } else { 0 },
            3 => out.int_val = st.props.line_spacing,
            4 => out.color = st.props.foreground,
            5 => out.color = st.props.background,
            6 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            7 => out.bool_val = if st.props.multi_select != 0 { 1 } else { 0 },
            8 => {
                if !st.in_design_mode && st.props.multi_select == 0 {
                    st.props.current = w32::SendMessageW(st.hwnd, LB_GETCURSEL, 0, 0) as i32;
                }
                out.int_val = if !st.in_design_mode && st.props.multi_select != 0 {
                    -1
                } else {
                    st.props.current
                };
            }
            9 => return save_string_array_blob(&st.props.items, &mut st.items_archive_cache, out),
            10 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.item_values.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.item_values.as_mut_ptr()
                    },
                    data_size: st.props.item_values.len() as i32,
                };
            }
            11 => out.text = ui_common::write_cstring_cache(&mut st.source_cache, &st.props.source),
            12 => out.text = ui_common::write_cstring_cache(&mut st.column_cache, &st.props.column),
            13 => out.bool_val = if st.props.remove_duplicates != 0 { 1 } else { 0 },
            _ => return 0,
        }
        1
    })
}

pub(super) unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    catch_ffi_panic(ptr::null_mut(), || {
        let state_ptr =
            ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *const ListBoxState;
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
        let mut p = ListBoxProps::default();
        if !p.load_raw(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
        ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
        ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
