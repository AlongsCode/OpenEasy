use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_lang_cnv_string, bytes_to_hglobal, create_window_utf8, cstr_to_string,
    ensure_hide_owner_window, kind_tag, set_blob_from_prop, w32, write_cstring_cache, PropWriter,
};
use crate::runtime::ui_host;

use super::helpers::ensure_winform_class_registered;
use super::props::WinFormProps;
use super::state::WinFormState;
use super::wnd_proc::{winform_msg_handler, winform_on_nc_destroy};

// WinForm `ITF_*` Component Callbacks

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_winform(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    h_menu_raw: Handle,
    mut x: i32,
    mut y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    h_design_raw: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    let mut props = WinFormProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let border = props.border.clamp(0, 6);
    props.border = border;

    let mut style = dw_style | w32::WS_CLIPCHILDREN;
    let mut ex_style = 0u32;

    if border != 0 {
        if !props.title.is_empty() || props.ctrl_btn == 1 {
            style |= w32::WS_CAPTION;
        }
        if props.ctrl_btn == 1 {
            style |= w32::WS_SYSMENU;
        }
        if in_design {
            ex_style |= w32::WS_EX_DLGMODALFRAME;
        } else {
            style |= w32::WS_DLGFRAME;
        }
    }
    match border {
        1 => style |= w32::WS_THICKFRAME,
        3 => {
            style |= w32::WS_THICKFRAME;
            ex_style |= w32::WS_EX_TOOLWINDOW;
        }
        4 => ex_style |= w32::WS_EX_TOOLWINDOW,
        5 => {
            style |= w32::WS_THICKFRAME;
            ex_style |= w32::WS_EX_CLIENTEDGE;
        }
        6 => ex_style |= w32::WS_EX_CLIENTEDGE,
        _ => {}
    }
    if props.max_btn == 1 {
        style |= w32::WS_MAXIMIZEBOX;
    }
    if props.min_btn == 1 {
        style |= w32::WS_MINIMIZEBOX;
    }

    if !in_design {
        match props.start_pos {
            1 => {
                x = (w32::GetSystemMetrics(w32::SM_CXSCREEN) - cx) / 2;
                y = (w32::GetSystemMetrics(w32::SM_CYSCREEN) - cy) / 2;
            }
            2 => style |= w32::WS_MINIMIZE,
            3 => {
                if (style & w32::WS_THICKFRAME) != 0 {
                    style |= w32::WS_MAXIMIZE;
                }
            }
            _ => {}
        }
    }

    if in_design {
        // Design mode: child window hosted inside IDE designer canvas (no thickframe/popup).
        style = (style & !(w32::WS_POPUP | w32::WS_THICKFRAME))
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS;
    } else if !h_parent_raw.is_null() {
        style = (style & !w32::WS_CHILD) | w32::WS_POPUP;
    } else {
        style &= !w32::WS_CHILD;
    }

    let h_create_parent = if !in_design && h_parent_raw.is_null() && props.show_in_taskbar == 0 {
        ensure_hide_owner_window()
    } else {
        h_parent_raw
    };

    let menu_or_id = if in_design {
        (u_id as usize) as Handle
    } else {
        h_menu_raw
    };

    let cls_name = ensure_winform_class_registered(&props.window_class);
    let hwnd = create_window_utf8(
        ex_style,
        &cls_name,
        &props.title,
        style,
        x,
        y,
        cx,
        cy,
        h_create_parent,
        menu_or_id,
    );
    if hwnd.is_null() {
        if !in_design && !h_menu_raw.is_null() {
            w32::DestroyMenu(h_menu_raw);
        }
        return 0;
    }

    let mut state = Box::new(WinFormState::new(
        props,
        win_form_id,
        unit_id,
        h_design_raw,
        h_parent_raw,
        in_design,
    ));
    state.hwnd = hwnd;

    if !state.props.title.is_empty() {
        let _ = edk::ui::win32::set_window_text_utf8(hwnd, &state.props.title);
    }
    state.apply_win_box_type();

    let mut rc = w32::RECT::default();
    w32::GetWindowRect(hwnd, &mut rc);
    if (rc.right - rc.left) != cx || (rc.bottom - rc.top) != cy {
        w32::MoveWindow(hwnd, x, y, cx, cy, 1);
    }
    state.apply_icon();
    state.rebuild_back_pic();
    if state.props.shape != 0 {
        state.apply_window_shape();
    }
    w32::SendMessageW(
        hwnd,
        w32::WM_SETFONT,
        w32::GetStockObject(w32::DEFAULT_GUI_FONT) as usize,
        1,
    );
    if !in_design && state.props.topmost == 1 {
        w32::SetWindowPos(
            hwnd,
            w32::HWND_TOPMOST,
            0,
            0,
            0,
            0,
            w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE,
        );
    }
    if state.props.movable == 0 {
        state.apply_movable();
    }

    let hunit = ui_host::register_native_unit(
        hwnd,
        ptr::null_mut(),
        win_form_id,
        unit_id,
        in_design,
        kind_tag::WIN_FORM,
        state,
        Some(winform_msg_handler),
        None,
        Some(winform_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    if w32::IsWindowVisible(hwnd) != 0 {
        w32::InvalidateRect(hwnd, ptr::null(), 1);
    }
    hunit
}

pub(super) unsafe extern "system" fn property_update_ui_winform(h_unit: HUnit, index: i32) -> Bool {
    ui_host::with_unit_state::<WinFormState, Bool>(h_unit, kind_tag::WIN_FORM, |st| {
        let p = &st.props;
        let enabled = match index {
            4 => !p.back_pic.is_empty(),              // 底图方式
            6 => !p.bg_music.is_empty(),              // 播放次数
            8 | 9 => p.border != 0 && p.ctrl_btn != 0, // 最大化/最小化按钮
            16 | 17 => p.f1_help != 0,                // 帮助文件名/帮助标志值
            _ => true,
        };
        if enabled { 1 } else { 0 }
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn notify_property_changed_winform(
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
    let _ = ui_host::with_unit_state::<WinFormState, ()>(h_unit, kind_tag::WIN_FORM, |st| {
        match index {
            0 => {
                let new_title = cstr_to_string(val.text);
                if st.props.title != new_title {
                    st.props.title = new_title;
                    let _ = edk::ui::win32::set_window_text_utf8(st.hwnd, &st.props.title);
                    st.apply_win_box_type();
                }
            }
            1 => {
                st.props.border = val.int_val.clamp(0, 6);
                st.apply_border();
            }
            2 => {
                st.props.back_color = val.color;
                st.invalidate_form();
            }
            3 => {
                if !set_blob_from_prop(&mut st.props.back_pic, val) {
                    return;
                }
                st.rebuild_back_pic();
                st.invalidate_form();
            }
            4 => {
                st.props.back_pic_mode = val.int_val.clamp(0, 3);
                if !st.props.back_pic.is_empty() {
                    st.invalidate_form();
                }
            }
            5 => {
                let _ = set_blob_from_prop(&mut st.props.bg_music, val);
            }
            6 => {
                st.props.play_times = val.int_val.clamp(0, 2);
            }
            7 => {
                st.props.ctrl_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            8 => {
                st.props.max_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            9 => {
                st.props.min_btn = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_win_box_type();
            }
            10 => {
                st.props.start_pos = val.int_val.clamp(0, 3);
                if !st.in_design_mode && !st.hwnd.is_null() && w32::IsWindowVisible(st.hwnd) != 0 {
                    match st.props.start_pos {
                        0 => {
                            w32::ShowWindow(st.hwnd, w32::SW_SHOWNORMAL);
                        }
                        1 => {
                            if w32::IsIconic(st.hwnd) != 0 || w32::IsZoomed(st.hwnd) != 0 {
                                w32::ShowWindow(st.hwnd, w32::SW_RESTORE);
                            }
                            let mut rc = w32::RECT::default();
                            w32::GetWindowRect(st.hwnd, &mut rc);
                            let nx = (w32::GetSystemMetrics(w32::SM_CXSCREEN)
                                - (rc.right - rc.left))
                                / 2;
                            let ny = (w32::GetSystemMetrics(w32::SM_CYSCREEN)
                                - (rc.bottom - rc.top))
                                / 2;
                            w32::SetWindowPos(
                                st.hwnd,
                                ptr::null_mut(),
                                nx,
                                ny,
                                0,
                                0,
                                w32::SWP_NOSIZE | w32::SWP_NOZORDER | w32::SWP_NOACTIVATE,
                            );
                        }
                        2 => {
                            w32::ShowWindow(st.hwnd, w32::SW_MINIMIZE);
                        }
                        3 => {
                            w32::ShowWindow(st.hwnd, w32::SW_MAXIMIZE);
                        }
                        _ => {}
                    }
                }
            }
            11 => {
                st.props.movable = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_movable();
            }
            12 => {
                if !set_blob_from_prop(&mut st.props.icon, val) {
                    return;
                }
                st.apply_icon();
            }
            13 => st.props.enter_move_focus = if val.bool_val != 0 { 1 } else { 0 },
            14 => st.props.esc_close = if val.bool_val != 0 { 1 } else { 0 },
            15 => st.props.f1_help = if val.bool_val != 0 { 1 } else { 0 },
            16 => st.props.help_file_name = cstr_to_string(val.file_name),
            17 => st.props.help_flags = val.int_val,
            18 => {
                st.props.show_in_taskbar = if val.bool_val != 0 { 1 } else { 0 };
                st.apply_show_in_taskbar();
            }
            19 => st.props.free_move = if val.bool_val != 0 { 1 } else { 0 },
            20 => {
                st.props.shape = val.int_val.clamp(0, 29);
                st.apply_window_shape();
            }
            21 => {
                st.props.topmost = if val.bool_val != 0 { 1 } else { 0 };
                if !st.in_design_mode && !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                    w32::SetWindowPos(
                        st.hwnd,
                        if st.props.topmost != 0 {
                            w32::HWND_TOPMOST
                        } else {
                            w32::HWND_NOTOPMOST
                        },
                        0,
                        0,
                        0,
                        0,
                        w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE,
                    );
                }
            }
            22 => st.props.keep_title_bar_active = if val.bool_val != 0 { 1 } else { 0 },
            23 => st.props.window_class = cstr_to_string(val.text),
            _ => {}
        }
    });
    0 // All window properties update in place without recreating the form HWND.
}

pub(super) unsafe extern "system" fn get_property_data_winform(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    if value.is_null() {
        return 0;
    }
    let out = &mut *value;
    ui_host::with_unit_state::<WinFormState, Bool>(h_unit, kind_tag::WIN_FORM, |st| {
        match index {
            0 => {
                st.sync_title_from_hwnd();
                out.text = write_cstring_cache(&mut st.title_cache, &st.props.title);
            }
            1 => out.int_val = st.props.border,
            2 => out.color = st.props.back_color,
            3 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.back_pic.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.back_pic.as_mut_ptr()
                    },
                    data_size: st.props.back_pic.len() as i32,
                };
            }
            4 => out.int_val = st.props.back_pic_mode,
            5 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.bg_music.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.bg_music.as_mut_ptr()
                    },
                    data_size: st.props.bg_music.len() as i32,
                };
            }
            6 => out.int_val = st.props.play_times,
            7 => out.bool_val = st.props.ctrl_btn,
            8 => out.bool_val = st.props.max_btn,
            9 => out.bool_val = st.props.min_btn,
            10 => {
                if st.in_design_mode || st.hwnd.is_null() {
                    out.int_val = st.props.start_pos;
                } else {
                    out.int_val = if w32::IsIconic(st.hwnd) != 0 {
                        2
                    } else if w32::IsZoomed(st.hwnd) != 0 {
                        3
                    } else {
                        0
                    };
                }
            }
            11 => out.bool_val = st.props.movable,
            12 => {
                out.data = UnitPropertyBinary {
                    data: if st.props.icon.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.icon.as_mut_ptr()
                    },
                    data_size: st.props.icon.len() as i32,
                };
            }
            13 => out.bool_val = st.props.enter_move_focus,
            14 => out.bool_val = st.props.esc_close,
            15 => out.bool_val = st.props.f1_help,
            16 => {
                out.file_name =
                    write_cstring_cache(&mut st.help_file_cache, &st.props.help_file_name);
            }
            17 => out.int_val = st.props.help_flags,
            18 => out.bool_val = st.props.show_in_taskbar,
            19 => out.bool_val = st.props.free_move,
            20 => out.int_val = st.props.shape,
            21 => out.bool_val = st.props.topmost,
            22 => out.bool_val = st.props.keep_title_bar_active,
            23 => {
                out.text = write_cstring_cache(&mut st.window_class_cache, &st.props.window_class);
            }
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn get_all_property_data_winform(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<WinFormState, Handle>(h_unit, kind_tag::WIN_FORM, |st| {
        st.sync_title_from_hwnd();
        let mut wr = PropWriter::with_capacity(
            128 + st.props.back_pic.len()
                + st.props.icon.len()
                + st.props.bg_music.len()
                + st.props.title.len()
                + st.props.help_file_name.len()
                + st.props.window_class.len(),
        );
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

pub(super) unsafe extern "system" fn get_icon_property_data_winform(
    all_data: *mut Byte,
    all_data_size: i32,
) -> Handle {
    let mut p = WinFormProps::default();
    if !p.load(all_data, all_data_size) || p.icon.is_empty() {
        return ptr::null_mut();
    }
    bytes_to_hglobal(&p.icon)
}

pub(super) unsafe extern "system" fn is_need_this_key_winform(_h_unit: HUnit, _key: Word) -> Bool {
    0
}

pub(super) unsafe extern "system" fn lang_cnv_winform(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = WinFormProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_string(&mut p.title, fn_cnv, param);
    apply_lang_cnv_string(&mut p.help_file_name, fn_cnv, param);
    apply_lang_cnv_string(&mut p.window_class, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(
        128 + p.back_pic.len()
            + p.icon.len()
            + p.bg_music.len()
            + p.title.len()
            + p.help_file_name.len()
            + p.window_class.len(),
    );
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}
