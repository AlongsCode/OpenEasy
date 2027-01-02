use super::*;

// 4. Subclass Message Handler & `ITF_*` Callbacks

#[cfg(windows)]
pub(super) unsafe fn drawpanel_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // DrawPanel is a Container (0x80): EDK Fast Path child reflection.
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }
    if state_raw.is_null() {
        return None;
    }
    match msg {
        w32::WM_ERASEBKGND => Some(1),
        w32::WM_SIZE => {
            let st = &mut *(state_raw as *mut DrawPanelState);
            st.write_x = 0;
            st.write_y = 0;
            st.recreate_backing(true);
            None
        }
        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let hdc = wparam as Handle;
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let st = &mut *(state_raw as *mut DrawPanelState);
                if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                    w32::BitBlt(
                        hdc,
                        rc.left,
                        rc.top,
                        rc.right - rc.left,
                        rc.bottom - rc.top,
                        st.backing_dc.get(),
                        0,
                        0,
                        w32::SRCCOPY,
                    );
                } else {
                    st.clear_panel_pixels(hdc, rc);
                }
            }
            Some(0)
        }
        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut dirty = w32::RECT::default();
                if w32::GetClipBox(hdc, &mut dirty) != gdi::ERROR && w32::IsRectEmpty(&dirty) == 0 {
                    let paint_event = {
                        let st = &mut *(state_raw as *mut DrawPanelState);
                        if st.backing_dc.is_valid() && st.backing_bmp.is_valid() {
                            w32::BitBlt(
                                hdc,
                                dirty.left,
                                dirty.top,
                                dirty.right - dirty.left,
                                dirty.bottom - dirty.top,
                                st.backing_dc.get(),
                                dirty.left,
                                dirty.top,
                                w32::SRCCOPY,
                            );
                            None
                        } else {
                            st.clear_panel_pixels(hdc, dirty);
                            if !st.in_design_mode && st.form_id != 0 {
                                let prev = st.active_draw_dc;
                                st.active_draw_dc = hdc;
                                Some((prev, st.form_id, st.unit_id, st.props.unit))
                            } else {
                                None
                            }
                        }
                    };
                    // Drop `&mut DrawPanelState` BEFORE invoking re-entrant `绘画` event!
                    if let Some((prev_dc, fid, uid, unit_mode)) = paint_event {
                        let saved = w32::SaveDC(hdc);
                        set_draw_unit(hdc, unit_mode);
                        let mut pts = [
                            w32::POINT {
                                x: dirty.left,
                                y: dirty.top,
                            },
                            w32::POINT {
                                x: dirty.right,
                                y: dirty.bottom,
                            },
                        ];
                        gdi::DPtoLP(hdc, pts.as_mut_ptr(), 2);
                        let _ = fire_unit_event_full(
                            fid,
                            uid,
                            0,
                            &[pts[0].x, pts[0].y, pts[1].x, pts[1].y],
                        );
                        if saved != 0 {
                            w32::RestoreDC(hdc, saved);
                        }
                        if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                            (*(state_raw as *mut DrawPanelState)).active_draw_dc = prev_dc;
                        }
                    }
                }
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        _ => None,
    }
}

#[cfg(windows)]
pub(super) unsafe fn drawpanel_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut DrawPanelState);
        st.drop_backing();
        st.hwnd = ptr::null_mut();
    }
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_draw_panel(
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
        let mut props = DrawPanelProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let in_design = bl_in_design_mode != 0;
        if !ensure_drawpanel_class() {
            return 0;
        }
        let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
        let hwnd = create_window_utf8(
            0,
            "_EL_DrawPanel",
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

        let mut state = Box::new(DrawPanelState::new(props, win_form_id, unit_id, in_design));
        state.hwnd = hwnd;
        apply_control_border(hwnd, state.props.border);
        state.recreate_pen();
        state.recreate_brush();
        state.recreate_font();
        if !in_design && state.props.auto_redraw != 0 {
            state.recreate_backing(false);
        }

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            in_design,
            DRAW_PANEL_KIND_TAG,
            state,
            Some(drawpanel_msg_handler),
            None,
            Some(drawpanel_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }
        hunit
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn notify_property_changed_draw_panel(
    h_unit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
    tip: *mut *mut c_char,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if !tip.is_null() {
            *tip = ptr::null_mut();
        }
        if value.is_null() {
            return 0;
        }
        let val = &*value;
        let _ = ui_host::with_unit_state::<DrawPanelState, ()>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
            match index {
                0 => {
                    let b = val.int_val.clamp(0, 5);
                    if st.props.border != b {
                        st.props.border = b;
                        apply_control_border(st.hwnd, b);
                    }
                }
                1 => {
                    if st.props.back_color != val.color {
                        st.props.back_color = val.color;
                        st.recreate_backing(false);
                        if !st.hwnd.is_null() {
                            w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                        }
                    }
                }
                2 => {
                    if !set_blob_from_prop(&mut st.props.pic, val) {
                        return;
                    }
                    st.drop_bg_pic();
                    st.recreate_backing(false);
                    if !st.hwnd.is_null() {
                        w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                    }
                }
                3 => {
                    st.props.back_pic_mode = val.int_val.clamp(0, 2);
                    st.recreate_backing(false);
                    if !st.hwnd.is_null() {
                        w32::InvalidateRect(st.hwnd, ptr::null(), 0);
                    }
                }
                4 => {
                    let b = if val.bool_val != 0 { 1 } else { 0 };
                    if st.props.auto_redraw != b {
                        st.props.auto_redraw = b;
                        if b != 0 {
                            st.recreate_backing(false);
                        } else {
                            st.drop_backing();
                        }
                    }
                }
                5 => {
                    st.props.unit = val.int_val.clamp(0, 5);
                    st.recreate_font();
                }
                6 => {
                    st.props.pen_style = val.int_val.clamp(0, 6);
                    st.recreate_pen();
                }
                7 => {
                    st.props.draw_rop2 = val.int_val.clamp(0, 15);
                }
                8 => {
                    st.props.pen_width = val.int_val.max(0);
                    st.recreate_pen();
                }
                9 => {
                    st.props.pen_color = val.color;
                    st.recreate_pen();
                }
                10 => {
                    st.props.brush_style = val.int_val.clamp(0, 55);
                    st.recreate_brush();
                }
                11 => {
                    st.props.brush_color = val.color;
                    st.recreate_brush();
                }
                12 => st.props.text_color = val.color,
                13 => st.props.text_back_color = val.color,
                14 => {
                    if !set_blob_from_prop(&mut st.props.font, val) {
                        return;
                    }
                    st.recreate_font();
                }
                _ => {}
            }
        });
        0
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_property_data_draw_panel(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        let out_ref = &mut *out;
        ui_host::with_unit_state::<DrawPanelState, Bool>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
            match index {
                0 => out_ref.int_val = st.props.border,
                1 => out_ref.color = st.props.back_color,
                2 => {
                    out_ref.data = UnitPropertyBinary {
                        data: if st.props.pic.is_empty() {
                            ptr::null_mut()
                        } else {
                            st.props.pic.as_mut_ptr()
                        },
                        data_size: st.props.pic.len() as i32,
                    };
                }
                3 => out_ref.int_val = st.props.back_pic_mode,
                4 => out_ref.bool_val = st.props.auto_redraw,
                5 => out_ref.int_val = st.props.unit,
                6 => out_ref.int_val = st.props.pen_style,
                7 => out_ref.int_val = st.props.draw_rop2,
                8 => out_ref.int_val = st.props.pen_width,
                9 => out_ref.color = st.props.pen_color,
                10 => out_ref.int_val = st.props.brush_style,
                11 => out_ref.color = st.props.brush_color,
                12 => out_ref.color = st.props.text_color,
                13 => out_ref.color = st.props.text_back_color,
                14 => {
                    out_ref.data = UnitPropertyBinary {
                        data: if st.props.font.is_empty() {
                            ptr::null_mut()
                        } else {
                            st.props.font.as_mut_ptr()
                        },
                        data_size: st.props.font.len() as i32,
                    };
                }
                15 | 16 => {
                    let mut rc = w32::RECT::default();
                    if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                        w32::GetClientRect(st.hwnd, &mut rc);
                    }
                    let mut pt = w32::POINT {
                        x: rc.right - rc.left,
                        y: rc.bottom - rc.top,
                    };
                    if st.props.unit != 0 && !st.hwnd.is_null() {
                        let dc = w32::GetDC(st.hwnd);
                        if !dc.is_null() {
                            let saved = w32::SaveDC(dc);
                            set_draw_unit(dc, st.props.unit);
                            gdi::DPtoLP(dc, &mut pt, 1);
                            if saved != 0 {
                                w32::RestoreDC(dc, saved);
                            }
                            w32::ReleaseDC(st.hwnd, dc);
                        }
                    }
                    out_ref.int_val = if index == 15 { pt.x } else { pt.y };
                }
                _ => return 0,
            }
            1
        })
        .unwrap_or(0)
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_all_property_data_draw_panel(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<DrawPanelState, Handle>(h_unit, DRAW_PANEL_KIND_TAG, |st| {
            let mut wr = PropWriter::with_capacity(64 + st.props.font.len() + st.props.pic.len());
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn lang_cnv_draw_panel(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = DrawPanelProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_font(&mut p.font, fn_cnv, param);
        let mut wr = PropWriter::with_capacity(64 + p.font.len() + p.pic.len());
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}
