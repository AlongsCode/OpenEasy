//! 影像框子类消息处理与 EDK `ITF_*` 组件回调。

use core::ffi::{c_char, c_void};
use core::mem::zeroed;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    apply_lang_cnv_string, cstr_to_string, ensure_common_controls, w32, write_cstring_cache,
    PropWriter,
};
use crate::runtime::ui_host;

use super::props::AnimateProps;
use super::state::{anim_w32, AnimateBoxState, ANIM_TIMER_ID};
use super::ANIMATE_BOX_KIND_TAG;

unsafe fn paint_centered_bmp_resource(hdc: Handle, client: w32::RECT, res_id: u32) {
    crate::types::timer::paint_centered_bmp_resource_ex(hdc, client, res_id, false);
}

unsafe fn animate_box_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }
    let st = &mut *(state_raw as *mut AnimateBoxState);

    if st.image_mode {
        match msg {
            w32::WM_ERASEBKGND => return Some(1),
            w32::WM_PAINT => {
                let mut ps: w32::PAINTSTRUCT = zeroed();
                let hdc = w32::BeginPaint(hwnd, &mut ps);
                if !hdc.is_null() {
                    let mut rc = w32::RECT::default();
                    w32::GetClientRect(hwnd, &mut rc);
                    st.paint_image_frame(hdc, rc);
                }
                w32::EndPaint(hwnd, &ps);
                return Some(0);
            }
            w32::WM_PRINTCLIENT if wparam != 0 => {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_image_frame(wparam as Handle, rc);
                return Some(0);
            }
            anim_w32::WM_TIMER if wparam == ANIM_TIMER_ID => {
                if st.frames.len() > 1 && st.props.play != 0 {
                    st.cur_frame += 1;
                    if st.cur_frame >= st.frames.len() {
                        st.cur_frame = 0;
                        st.loops_completed += 1;
                        if st.props.play_count > 0 && st.loops_completed >= st.props.play_count {
                            st.cur_frame = st.frames.len() - 1;
                            st.stop_image_timer();
                            w32::InvalidateRect(hwnd, ptr::null(), 0);
                            return Some(0);
                        }
                    }
                    st.schedule_next_frame();
                    w32::InvalidateRect(hwnd, ptr::null(), 0);
                } else {
                    st.stop_image_timer();
                }
                return Some(0);
            }
            _ => {}
        }
    } else if st.in_design_mode {
        if msg == w32::WM_PAINT {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_centered_bmp_resource(hdc, rc, 1014);
                w32::DrawEdge(hdc, &mut rc, w32::EDGE_SUNKEN, w32::BF_RECT);
            }
            w32::EndPaint(hwnd, &ps);
            return Some(0);
        }
        if msg == w32::WM_PRINTCLIENT && wparam != 0 {
            let mut rc = w32::RECT::default();
            w32::GetClientRect(hwnd, &mut rc);
            paint_centered_bmp_resource(wparam as Handle, rc, 1014);
            w32::DrawEdge(wparam as Handle, &mut rc, w32::EDGE_SUNKEN, w32::BF_RECT);
            return Some(0);
        }
    }

    if msg == w32::WM_DESTROY {
        st.stop_image_timer();
    }
    None
}

unsafe fn animate_box_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut AnimateBoxState);
        st.stop_image_timer();
        st.hwnd = ptr::null_mut();
    }
}

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_animate_box(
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

        let mut props = AnimateProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }

        let in_design = bl_in_design_mode != 0;
        let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        if props.center != 0 {
            style |= anim_w32::ACS_CENTER;
        }
        if props.transparent != 0 {
            style |= anim_w32::ACS_TRANSPARENT;
        }

        let hwnd = crate::runtime::ui_common::create_window_utf8(
            0,
            "SysAnimate32",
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

        let mut state = Box::new(AnimateBoxState::new(props, in_design));
        state.hwnd = hwnd;
        if !in_design && !state.props.file.is_empty() {
            state.open_media();
        }

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            in_design,
            ANIMATE_BOX_KIND_TAG,
            state,
            Some(animate_box_msg_handler),
            None,
            Some(animate_box_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        hunit
    })
}

pub(super) unsafe extern "system" fn notify_property_changed_animate_box(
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
        ui_host::with_unit_state::<AnimateBoxState, Bool>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
            match index {
                0 => {
                    st.props.file = cstr_to_string(val.file_name);
                    if !st.in_design_mode {
                        st.open_media();
                    }
                    0
                }
                1 => {
                    let nv = if val.bool_val != 0 { 1 } else { 0 };
                    if st.props.center != nv {
                        st.props.center = nv;
                        return 1; // ACS_CENTER change requires control recreation
                    }
                    0
                }
                2 => {
                    let nv = if val.bool_val != 0 { 1 } else { 0 };
                    if st.props.transparent != nv {
                        st.props.transparent = nv;
                        return 1; // ACS_TRANSPARENT change requires control recreation
                    }
                    0
                }
                3 => {
                    st.props.play = if val.bool_val != 0 { 1 } else { 0 };
                    st.start_playback();
                    0
                }
                4 => {
                    st.props.play_count = val.int_val;
                    if !st.in_design_mode && st.props.play != 0 {
                        st.start_playback();
                    }
                    0
                }
                _ => 0,
            }
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_property_data_animate_box(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        let out_ref = &mut *out;
        ui_host::with_unit_state::<AnimateBoxState, Bool>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
            match index {
                0 => out_ref.file_name = write_cstring_cache(&mut st.file_cache, &st.props.file),
                1 => out_ref.bool_val = st.props.center,
                2 => out_ref.bool_val = st.props.transparent,
                3 => out_ref.bool_val = st.props.play,
                4 => out_ref.int_val = st.props.play_count,
                _ => return 0,
            }
            1
        })
        .unwrap_or(0)
    })
}

pub(super) unsafe extern "system" fn get_all_property_data_animate_box(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<AnimateBoxState, Handle>(h_unit, ANIMATE_BOX_KIND_TAG, |st| {
            let mut wr = PropWriter::with_capacity(32 + st.props.file.len());
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

pub(super) unsafe extern "system" fn lang_cnv_animate_box(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = AnimateProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.file, fn_cnv, param);
        let mut wr = PropWriter::with_capacity(32 + p.file.len());
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
