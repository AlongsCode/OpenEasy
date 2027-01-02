use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_lang_cnv_font, apply_lang_cnv_string, create_window_utf8, ensure_common_controls,
    modify_style, set_blob_from_prop, w32, PropWriter,
};
use crate::runtime::ui_host;

use super::props::{
    ensure_hidden_tab_class, load_string_array_blob, save_string_array_blob, tab_direction_style,
    TabProps,
};
use super::state::{chk_cur_child_tab_detached, tab_msg_handler, tab_on_nc_destroy, TabState};
use super::{tab_w32, TAB_KIND_TAG};

// `ITF_*` Component Callbacks

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_tab(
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
    h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = TabProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let native_tab = in_design || props.hidden == 0;
    let mut style = dw_style | w32::WS_CHILD;
    let mut ex_style = 0u32;
    let cls_name: &str;

    if native_tab {
        ensure_common_controls();
        cls_name = "SysTabControl32";
        if props.hidden == 1 {
            style |= tab_w32::TCS_BOTTOM;
        } else {
            style |= tab_direction_style(props.direction);
            if props.multiline == 1 {
                style |= tab_w32::TCS_MULTILINE;
            }
        }
    } else {
        if !ensure_hidden_tab_class() {
            return 0;
        }
        cls_name = "_EL_HiddenTab";
        if props.fill_background == 0 {
            ex_style |= w32::WS_EX_TRANSPARENT;
        }
        style |= w32::WS_CLIPSIBLINGS;
    }

    let hwnd = create_window_utf8(
        ex_style,
        cls_name,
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

    let mut state = Box::new(TabState::new(
        props,
        win_form_id,
        unit_id,
        h_design_raw,
        in_design,
    ));
    state.hwnd = hwnd;
    state.apply_font();
    if native_tab {
        state.rebuild_native_tab_items();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        TAB_KIND_TAG,
        state,
        Some(tab_msg_handler),
        None,
        Some(tab_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

pub(super) unsafe extern "system" fn notify_property_changed_tab(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() {
        *tip = ptr::null_mut();
    }
    if value.is_null() {
        return 0;
    }
    let val = &*value;
    let mut chk_params: Option<(Handle, Handle, bool, u32, u32)> = None;
    let need_recreate = ui_host::with_unit_state::<TabState, Bool>(h_unit, TAB_KIND_TAG, |st| {
        match index {
            0 => {
                st.props.direction = val.int_val.clamp(0, 3);
                if st.props.hidden == 0 {
                    if st.props.direction == 3 {
                        return 1;
                    }
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_direction_style(st.props.direction),
                        w32::SWP_NOACTIVATE | w32::SWP_NOZORDER,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                }
                0
            }
            1 => {
                st.props.multiline = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.hidden == 0 || st.in_design_mode {
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_MULTILINE,
                        if st.props.multiline == 1 {
                            tab_w32::TCS_MULTILINE
                        } else {
                            0
                        },
                        w32::SWP_NOSIZE
                            | w32::SWP_NOMOVE
                            | w32::SWP_NOZORDER
                            | w32::SWP_NOACTIVATE,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                }
                0
            }
            2 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
                0
            }
            3 => {
                let d = val.data;
                if load_string_array_blob(&mut st.props.captions, d.data, d.data_size, true) {
                    // Sync live control items immediately too, AND return 1 for host rebuild parity.
                    st.rebuild_native_tab_items();
                    chk_params = Some(st.notify_tab_visible_params());
                    1
                } else {
                    0
                }
            }
            4 => {
                st.pick_tab(val.int_val);
                chk_params = Some(st.notify_tab_visible_params());
                0
            }
            5 => {
                st.props.hidden = if val.bool_val != 0 { 1 } else { 0 };
                if st.props.hidden == 1 {
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_w32::TCS_BOTTOM,
                        w32::SWP_NOSIZE
                            | w32::SWP_NOMOVE
                            | w32::SWP_NOZORDER
                            | w32::SWP_NOACTIVATE,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                    0
                } else {
                    if st.props.direction == 3 {
                        return 1;
                    }
                    modify_style(
                        st.hwnd,
                        tab_w32::TCS_VERTICAL | tab_w32::TCS_BOTTOM,
                        tab_direction_style(st.props.direction),
                        w32::SWP_NOACTIVATE | w32::SWP_NOZORDER,
                    );
                    w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                    0
                }
            }
            6 => {
                st.props.fill_background = if val.bool_val != 0 { 1 } else { 0 };
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                0
            }
            7 => {
                st.props.background = val.color;
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
                0
            }
            _ => 0,
        }
    })
    .unwrap_or(0);

    if let Some((h, dh, design, fid, uid)) = chk_params {
        chk_cur_child_tab_detached(h, dh, design, fid, uid);
    }
    need_recreate
}

pub(super) unsafe extern "system" fn get_property_data_tab(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<TabState, Bool>(h_unit, TAB_KIND_TAG, |st| {
        match index {
            0 => out_ref.int_val = st.props.direction,
            1 => out_ref.bool_val = if st.props.multiline != 0 { 1 } else { 0 },
            2 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            3 => {
                return save_string_array_blob(
                    &st.props.captions,
                    &mut st.caption_archive_cache,
                    out_ref,
                );
            }
            4 => out_ref.int_val = st.get_cur_tab(),
            5 => out_ref.bool_val = if st.props.hidden != 0 { 1 } else { 0 },
            6 => out_ref.bool_val = if st.props.fill_background != 0 { 1 } else { 0 },
            7 => out_ref.color = st.props.background,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn get_all_property_data_tab(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<TabState, Handle>(h_unit, TAB_KIND_TAG, |st| {
        if st.is_native_tab() && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
            let sel = w32::SendMessageW(st.hwnd, tab_w32::TCM_GETCURSEL, 0, 0) as i32;
            if sel >= 0 {
                st.props.current = sel;
            }
        }
        let mut wr = PropWriter::with_capacity(64 + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

pub(super) unsafe extern "system" fn lang_cnv_tab(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = TabProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    for cap in &mut p.captions {
        apply_lang_cnv_string(cap, fn_cnv, param);
    }
    let mut wr = PropWriter::with_capacity(64 + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}
