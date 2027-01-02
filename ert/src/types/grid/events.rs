use super::*;

#[cfg(windows)]
pub(super) unsafe extern "system" fn inline_edit_subclass(
    hwnd: w32::HWND,
    msg: u32,
    wparam: usize,
    lparam: isize,
    _uid_subclass: usize,
    ref_data: usize,
) -> isize {
    crate::types::catch_ffi_panic_or_else(
        || ds_w32::DefSubclassProc(hwnd, msg, wparam, lparam),
        || {
            let hunit = ref_data as HUnit;
            if msg == ds_w32::WM_KEYDOWN {
                let vk = wparam as u32;
                if vk == ds_w32::VK_RETURN || vk == ds_w32::VK_ESCAPE || vk == ds_w32::VK_TAB {
                    let shift = w32::GetKeyState(VK_SHIFT) < 0;
                    let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
                        st.end_inline_edit(vk != ds_w32::VK_ESCAPE);
                        if !st.hwnd.is_null() {
                            w32::SetFocus(st.hwnd);
                        }
                        if vk == ds_w32::VK_TAB {
                            st.move_caret_by(0, if shift { -1 } else { 1 }, false);
                        }
                    });
                    return 0;
                }
            } else if msg == ds_w32::WM_KILLFOCUS {
                let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
                    st.end_inline_edit(true);
                });
                return 0;
            }
            ds_w32::DefSubclassProc(hwnd, msg, wparam, lparam)
        },
    )
}

#[cfg(windows)]
pub(super) unsafe fn grid_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    let st = &mut *(state_ptr as *mut GridState);
    match msg {
        WM_EL_SET_UNIT_NAME => {
            let reg_id = st.reg_id;
            let ds_name = st.props.data_source_name.clone();
            data_src::reg_update_binding(reg_id, &ds_name);
            Some(0)
        }
        ds_w32::WM_ERASEBKGND => Some(1),
        ds_w32::WM_PAINT => {
            let mut ps = w32::PAINTSTRUCT::default();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_grid(hdc, &rc);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }
        ds_w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                st.paint_grid(wparam as w32::HDC, &rc);
            }
            Some(0)
        }
        ds_w32::WM_SIZE => {
            st.update_scrollbars();
            st.repaint();
            None
        }
        ds_w32::WM_HSCROLL => {
            if st.provider().is_some() {
                let (_, max_sc) = st.max_scroll();
                let (_, page_c) = st.visible_body_counts();
                let page_step = page_c.max(1);
                match ds_w32::loword_u16(wparam) {
                    ds_w32::SB_LINELEFT => st.scroll_col -= 1,
                    ds_w32::SB_LINERIGHT => st.scroll_col += 1,
                    ds_w32::SB_PAGELEFT => st.scroll_col -= page_step,
                    ds_w32::SB_PAGERIGHT => st.scroll_col += page_step,
                    ds_w32::SB_THUMBTRACK | ds_w32::SB_THUMBPOSITION => {
                        st.scroll_col = ds_w32::hiword_u16(wparam) as i32;
                    }
                    _ => {}
                }
                st.scroll_col = st.scroll_col.clamp(0, max_sc);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_VSCROLL => {
            if st.provider().is_some() {
                let (max_sr, _) = st.max_scroll();
                let (page_r, _) = st.visible_body_counts();
                let page_step = page_r.max(1);
                match ds_w32::loword_u16(wparam) {
                    ds_w32::SB_LINEUP => st.scroll_row -= 1,
                    ds_w32::SB_LINEDOWN => st.scroll_row += 1,
                    ds_w32::SB_PAGEUP => st.scroll_row -= page_step,
                    ds_w32::SB_PAGEDOWN => st.scroll_row += page_step,
                    ds_w32::SB_THUMBTRACK | ds_w32::SB_THUMBPOSITION => {
                        st.scroll_row = ds_w32::hiword_u16(wparam) as i32;
                    }
                    _ => {}
                }
                st.scroll_row = st.scroll_row.clamp(0, max_sr);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_MOUSEWHEEL => {
            if st.provider().is_some() {
                let delta = ds_w32::hiword_u16(wparam) as i16;
                let (max_sr, _) = st.max_scroll();
                st.scroll_row = (st.scroll_row + if delta < 0 { 3 } else { -3 }).clamp(0, max_sr);
                st.end_inline_edit(true);
                st.update_scrollbars();
                st.repaint();
            }
            Some(0)
        }
        ds_w32::WM_SETCURSOR => {
            if !st.in_design && ds_w32::loword_u16(lparam as usize) == ds_w32::HTCLIENT {
                let mut pt = w32::POINT::default();
                w32::GetCursorPos(&mut pt);
                ds_w32::ScreenToClient(hwnd, &mut pt);
                if st.hit_test_col_divider(pt) >= 0 {
                    ds_w32::SetCursor(ds_w32::LoadCursorW(ptr::null_mut(), 32644usize as *const u16));
                    return Some(1);
                }
                if st.hit_test_row_divider(pt) >= 0 {
                    ds_w32::SetCursor(ds_w32::LoadCursorW(ptr::null_mut(), 32645usize as *const u16));
                    return Some(1);
                }
            }
            None
        }
        ds_w32::WM_LBUTTONDOWN => {
            if !st.in_design {
                w32::SetFocus(hwnd);
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                let col_div = st.hit_test_col_divider(pt);
                if col_div >= 0 {
                    st.resize_col = col_div;
                    st.resize_start = pt.x;
                    st.resize_orig = st.provider().map_or(DEFAULT_COL_WIDTH, |prov| {
                        prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_width(col_div)
                    });
                    ds_w32::SetCapture(hwnd);
                    return None;
                }
                let row_div = st.hit_test_row_divider(pt);
                if row_div >= 0 {
                    st.resize_row = row_div;
                    st.resize_start = pt.y;
                    st.resize_orig = st.provider().map_or(DEFAULT_ROW_HEIGHT, |prov| {
                        prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_height(row_div)
                    });
                    ds_w32::SetCapture(hwnd);
                    return None;
                }
                if st.props.show_ruler != 0 && st.props.enable_sel != 0 {
                    if pt.x >= 0 && pt.x < RULER_COL_W && pt.y >= 0 && pt.y < RULER_ROW_H {
                        st.select_all(true);
                        return None;
                    }
                    if pt.y >= 0 && pt.y < RULER_ROW_H && pt.x >= RULER_COL_W {
                        if let Some(hc) = st.hit_test_col_at_x(pt.x, false) {
                            let mr = st.provider().map_or(0, |prov| {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_count()
                            });
                            if mr > 0 {
                                st.sel_anchor_r = 0;
                                st.sel_anchor_c = hc;
                                st.sel_end_r = mr - 1;
                                st.sel_end_c = hc;
                                st.set_selection(0, hc, mr, 1, true);
                                st.sel_mode = 3;
                                ds_w32::SetCapture(hwnd);
                            }
                        }
                        return None;
                    }
                    if pt.x >= 0 && pt.x < RULER_COL_W && pt.y >= RULER_ROW_H {
                        if let Some(hr) = st.hit_test_row_at_y(pt.y, false) {
                            let mc = st.provider().map_or(0, |prov| {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_count()
                            });
                            if mc > 0 {
                                st.sel_anchor_r = hr;
                                st.sel_anchor_c = 0;
                                st.sel_end_r = hr;
                                st.sel_end_c = mc - 1;
                                st.set_selection(hr, 0, 1, mc, true);
                                st.sel_mode = 2;
                                ds_w32::SetCapture(hwnd);
                            }
                        }
                        return None;
                    }
                }
                if let Some((hr, hc)) = st.hit_test_cell(pt) {
                    let shift = w32::GetKeyState(VK_SHIFT) < 0;
                    if shift && st.props.enable_sel != 0 && st.caret_row >= 0 && st.caret_col >= 0 {
                        st.extend_selection_to(hr, hc, true);
                    } else {
                        st.set_caret(hr, hc, true);
                    }
                    if st.props.enable_sel != 0 {
                        st.sel_mode = 1;
                        ds_w32::SetCapture(hwnd);
                    }
                }
            }
            None
        }
        ds_w32::WM_MOUSEMOVE => {
            if !st.in_design && (wparam & ds_w32::MK_LBUTTON) != 0 {
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                if st.resize_col >= 0 {
                    if let Some(prov) = st.provider() {
                        let (dx, _) = st.get_dpi();
                        let delta_mm = px_delta_to_mm01(pt.x - st.resize_start, st.props.scale, dx);
                        prov.lock().unwrap_or_else(|e| e.into_inner()).set_col_width(
                            st.resize_col,
                            1,
                            (st.resize_orig + delta_mm).max(20),
                        );
                        st.repaint();
                    }
                } else if st.resize_row >= 0 {
                    if let Some(prov) = st.provider() {
                        let (_, dy) = st.get_dpi();
                        let delta_mm = px_delta_to_mm01(pt.y - st.resize_start, st.props.scale, dy);
                        prov.lock().unwrap_or_else(|e| e.into_inner()).set_row_height(
                            st.resize_row,
                            1,
                            (st.resize_orig + delta_mm).max(20),
                        );
                        st.repaint();
                    }
                } else if st.sel_mode == 1 {
                    if let Some((hr, hc)) = st.hit_test_cell(pt) {
                        if hr != st.sel_end_r || hc != st.sel_end_c {
                            st.extend_selection_to(hr, hc, true);
                        }
                    }
                } else if st.sel_mode == 2 {
                    if let Some(hr) = st.hit_test_row_at_y(pt.y, true) {
                        let mc = st.provider().map_or(0, |prov| {
                            prov.lock().unwrap_or_else(|e| e.into_inner()).get_col_count()
                        });
                        if mc > 0 {
                            let r0 = st.sel_anchor_r.min(hr);
                            let nr = (hr - st.sel_anchor_r).abs() + 1;
                            st.sel_end_r = hr;
                            st.sel_end_c = mc - 1;
                            if r0 != st.caret_row
                                || st.caret_col != 0
                                || nr != st.sel_rows
                                || mc != st.sel_cols
                            {
                                st.set_selection(r0, 0, nr, mc, true);
                            }
                        }
                    }
                } else if st.sel_mode == 3 {
                    if let Some(hc) = st.hit_test_col_at_x(pt.x, true) {
                        let mr = st.provider().map_or(0, |prov| {
                            prov.lock().unwrap_or_else(|e| e.into_inner()).get_row_count()
                        });
                        if mr > 0 {
                            let c0 = st.sel_anchor_c.min(hc);
                            let nc = (hc - st.sel_anchor_c).abs() + 1;
                            st.sel_end_r = mr - 1;
                            st.sel_end_c = hc;
                            if st.caret_row != 0
                                || c0 != st.caret_col
                                || mr != st.sel_rows
                                || nc != st.sel_cols
                            {
                                st.set_selection(0, c0, mr, nc, true);
                            }
                        }
                    }
                }
            }
            None
        }
        ds_w32::WM_LBUTTONUP => {
            if st.resize_col >= 0 {
                let c = st.resize_col;
                st.resize_col = -1;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
                st.update_scrollbars();
                st.repaint();
                if !st.in_design {
                    fire_unit_event_full(st.form_id, st.unit_id, 4, &[c + 1]);
                }
            } else if st.resize_row >= 0 {
                let r = st.resize_row;
                st.resize_row = -1;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
                st.update_scrollbars();
                st.repaint();
                if !st.in_design {
                    fire_unit_event_full(st.form_id, st.unit_id, 3, &[r + 1]);
                }
            } else if st.sel_mode != 0 {
                st.sel_mode = 0;
                if ds_w32::GetCapture() == hwnd {
                    ds_w32::ReleaseCapture();
                }
            }
            None
        }
        ds_w32::WM_CAPTURECHANGED => {
            st.resize_col = -1;
            st.resize_row = -1;
            st.sel_mode = 0;
            None
        }
        ds_w32::WM_LBUTTONDBLCLK => {
            if !st.in_design {
                let pt = w32::POINT {
                    x: ds_w32::loword_i16(lparam),
                    y: ds_w32::hiword_i16(lparam),
                };
                if let Some((hr, hc)) = st.hit_test_cell(pt) {
                    st.set_caret(hr, hc, true);
                    st.begin_inline_edit(None);
                }
            }
            None
        }
        ds_w32::WM_KEYDOWN => {
            if !st.in_design && st.provider().is_some() {
                let ctrl = w32::GetKeyState(ds_w32::VK_CONTROL) < 0;
                let shift = w32::GetKeyState(VK_SHIFT) < 0;
                if ctrl && wparam == b'A' as usize {
                    if st.props.enable_sel != 0 {
                        st.select_all(true);
                    }
                    return Some(0);
                }
                if ctrl && wparam == b'C' as usize {
                    st.copy_range(st.caret_row, st.caret_col, st.sel_rows, st.sel_cols);
                    return Some(0);
                }
                if ctrl && wparam == b'X' as usize {
                    if st.caret_row >= 0 && st.caret_col >= 0 {
                        st.copy_range(st.caret_row, st.caret_col, st.sel_rows, st.sel_cols);
                        if !st.ds_is_read_only() {
                            if let Some(prov) = st.provider() {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).empty_cells(
                                    st.caret_row,
                                    st.caret_col,
                                    st.sel_rows,
                                    st.sel_cols,
                                );
                            }
                            st.repaint();
                            fire_unit_event_full(
                                st.form_id,
                                st.unit_id,
                                2,
                                &[st.caret_row + 1, st.caret_col + 1, st.sel_rows, st.sel_cols],
                            );
                        }
                    }
                    return Some(0);
                }
                if ctrl && wparam == b'V' as usize {
                    st.paste_at(st.caret_row, st.caret_col);
                    return Some(0);
                }
                match wparam as u32 {
                    ds_w32::VK_LEFT => {
                        st.move_caret_by(0, -1, shift);
                        return Some(0);
                    }
                    ds_w32::VK_RIGHT => {
                        st.move_caret_by(0, 1, shift);
                        return Some(0);
                    }
                    ds_w32::VK_TAB => {
                        st.move_caret_by(0, if shift { -1 } else { 1 }, false);
                        return Some(0);
                    }
                    ds_w32::VK_UP => {
                        st.move_caret_by(-1, 0, shift);
                        return Some(0);
                    }
                    ds_w32::VK_DOWN => {
                        st.move_caret_by(1, 0, shift);
                        return Some(0);
                    }
                    VK_HOME => {
                        let tr = if ctrl { 0 } else if shift { st.sel_end_r } else { st.caret_row };
                        if shift && st.props.enable_sel != 0 {
                            st.extend_selection_to(tr, 0, true);
                        } else {
                            st.set_caret(tr, 0, true);
                        }
                        return Some(0);
                    }
                    VK_END => {
                        let (mr, mc) = st.provider().map_or((0, 0), |prov| {
                            let p = prov.lock().unwrap_or_else(|e| e.into_inner());
                            (p.get_row_count(), p.get_col_count())
                        });
                        if mr > 0 && mc > 0 {
                            let tr = if ctrl {
                                mr - 1
                            } else if shift {
                                st.sel_end_r
                            } else {
                                st.caret_row
                            };
                            if shift && st.props.enable_sel != 0 {
                                st.extend_selection_to(tr, mc - 1, true);
                            } else {
                                st.set_caret(tr, mc - 1, true);
                            }
                        }
                        return Some(0);
                    }
                    VK_PRIOR => {
                        let (vis_r, _) = st.visible_body_counts();
                        st.move_caret_by(-vis_r.max(1), 0, shift);
                        return Some(0);
                    }
                    VK_NEXT => {
                        let (vis_r, _) = st.visible_body_counts();
                        st.move_caret_by(vis_r.max(1), 0, shift);
                        return Some(0);
                    }
                    ds_w32::VK_RETURN | ds_w32::VK_F2 => {
                        st.begin_inline_edit(None);
                        return Some(0);
                    }
                    ds_w32::VK_DELETE => {
                        if !st.ds_is_read_only() && st.caret_row >= 0 && st.caret_col >= 0 {
                            if let Some(prov) = st.provider() {
                                prov.lock().unwrap_or_else(|e| e.into_inner()).empty_cells(
                                    st.caret_row,
                                    st.caret_col,
                                    st.sel_rows,
                                    st.sel_cols,
                                );
                            }
                            st.repaint();
                            fire_unit_event_full(
                                st.form_id,
                                st.unit_id,
                                2,
                                &[st.caret_row + 1, st.caret_col + 1, st.sel_rows, st.sel_cols],
                            );
                        }
                        return Some(0);
                    }
                    _ => {}
                }
            }
            None
        }
        ds_w32::WM_CHAR => {
            if !st.in_design && wparam >= 32 && wparam != 127 {
                st.begin_inline_edit(Some(wparam as u16));
                return Some(0);
            }
            None
        }
        _ => None,
    }
}

#[cfg(windows)]
pub(super) unsafe fn grid_wants_key(_state: *mut c_void, vk: u32) -> bool {
    matches!(vk, ds_w32::VK_RETURN | ds_w32::VK_TAB | ds_w32::VK_ESCAPE)
}

#[cfg(windows)]
pub(super) unsafe fn grid_on_nc_destroy(state_ptr: *mut c_void, _hwnd: Handle) {
    let st = &mut *(state_ptr as *mut GridState);
    st.end_inline_edit(false);
    if st.reg_id != 0 {
        data_src::reg_unregister_binding(st.reg_id);
        st.reg_id = 0;
    }
    st.unbind_datasrc();
    notify_unit_destroyed(st.form_id, st.unit_id);
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn create_grid(
    all_data: *mut Byte,
    all_data_size: i32,
    style: Dword,
    h_parent_raw: Handle,
    u_id: u32,
    _h_menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _h_design_wnd: Handle,
    bl_in_design_mode: Bool,
) -> HUnit {
    crate::types::catch_ffi_panic(0, || {
        let mut props = GridProps::default();
        if !props.load(all_data, all_data_size) {
            return 0;
        }
        let null_br = w32::GetStockObject(ds_w32::NULL_BRUSH);
        ensure_window_class_registered(
            "_EL_Grid",
            w32::CS_DBLCLKS | w32::CS_HREDRAW | w32::CS_VREDRAW,
            null_br,
        );

        let wnd_style = style
            | w32::WS_CHILD
            | w32::WS_CLIPSIBLINGS
            | w32::WS_HSCROLL
            | w32::WS_VSCROLL
            | w32::WS_TABSTOP;
        let hwnd = crate::runtime::ui_common::create_window_utf8(
            ds_w32::WS_EX_CLIENTEDGE,
            "_EL_Grid",
            "",
            wnd_style,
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

        let ds_name = props.data_source_name.clone();
        let state = Box::new(GridState {
            hwnd,
            hunit: 0,
            form_id: win_form_id,
            unit_id,
            in_design: bl_in_design_mode != 0,
            props,
            ds: None,
            reg_id: 0,
            observer_key: 0,
            caret_row: 0,
            caret_col: 0,
            sel_rows: 1,
            sel_cols: 1,
            scroll_row: 0,
            scroll_col: 0,
            edit_hwnd: ptr::null_mut(),
            edit_font: ScopedHFont::new(ptr::null_mut()),
            edit_row: -1,
            edit_col: -1,
            sel_mode: 0,
            sel_anchor_r: 0,
            sel_anchor_c: 0,
            sel_end_r: 0,
            sel_end_c: 0,
            resize_col: -1,
            resize_row: -1,
            resize_start: 0,
            resize_orig: 0,
            text_cache: Vec::new(),
        });

        let hunit = ui_host::register_native_unit(
            hwnd,
            h_parent_raw,
            win_form_id,
            unit_id,
            bl_in_design_mode != 0,
            KIND_GRID,
            state,
            Some(grid_msg_handler),
            Some(grid_wants_key),
            Some(grid_on_nc_destroy),
        );
        if hunit == 0 {
            w32::DestroyWindow(hwnd);
            return 0;
        }

        let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
            st.hunit = hunit;
            st.observer_key = hunit;
        });

        let rebind_cb = Arc::new(move |next_ds: Option<SharedDataSource>| {
            let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
                st.bind_datasrc(next_ds);
            });
        });
        let reg_id = data_src::reg_register_binding(win_form_id, &ds_name, rebind_cb);
        let _ = ui_host::with_unit_state::<GridState, ()>(hunit, KIND_GRID, |st| {
            st.reg_id = reg_id;
        });
        hunit
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_property_data_grid(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        if out.is_null() {
            return 0;
        }
        ui_host::with_unit_state::<GridState, Bool>(h_unit, KIND_GRID, |st| {
            let o = &mut *out;
            let p = &st.props;
            match index {
                0 => {
                    o.text = write_cstring_cache(&mut st.text_cache, &p.data_source_name);
                    1
                }
                1 => { o.color = p.line_color; 1 }
                2 => { o.color = p.back_color; 1 }
                3 => { o.int_val = p.scale; 1 }
                4 => { o.bool_val = p.enable_sel; 1 }
                5 => { o.bool_val = p.show_ruler; 1 }
                6 => { o.bool_val = p.show_hide; 1 }
                7 => { o.bool_val = p.disable_resize_row; 1 }
                8 => { o.bool_val = p.disable_resize_col; 1 }
                9 => { o.bool_val = p.auto_extend; 1 }
                _ => 0,
            }
        })
        .unwrap_or(0)
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn notify_property_changed_grid(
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
        let rebind: Option<(usize, String)> =
            ui_host::with_unit_state::<GridState, Option<(usize, String)>>(h_unit, KIND_GRID, |st| {
                match index {
                    0 => {
                        st.props.data_source_name = cstr_to_string(val.text);
                        return Some((st.reg_id, st.props.data_source_name.clone()));
                    }
                    1 => st.props.line_color = val.color,
                    2 => st.props.back_color = val.color,
                    3 => st.props.scale = val.int_val.clamp(20, 1000),
                    4 => {
                        st.props.enable_sel = if val.bool_val != 0 { 1 } else { 0 };
                        if st.props.enable_sel == 0 && st.caret_row >= 0 && st.caret_col >= 0 {
                            if let Some(prov) = st.provider() {
                                let pr = prov.lock().unwrap_or_else(|e| e.into_inner());
                                let (r0, c0, r1, c1) = pr.get_merge_bounds(st.caret_row, st.caret_col);
                                st.caret_row = r0;
                                st.caret_col = c0;
                                st.sel_rows = r1 - r0 + 1;
                                st.sel_cols = c1 - c0 + 1;
                                st.sel_anchor_r = r0;
                                st.sel_anchor_c = c0;
                                st.sel_end_r = r1;
                                st.sel_end_c = c1;
                            } else {
                                st.sel_rows = 1;
                                st.sel_cols = 1;
                            }
                            st.sel_mode = 0;
                        }
                    }
                    5 => st.props.show_ruler = if val.bool_val != 0 { 1 } else { 0 },
                    6 => st.props.show_hide = if val.bool_val != 0 { 1 } else { 0 },
                    7 => st.props.disable_resize_row = if val.bool_val != 0 { 1 } else { 0 },
                    8 => st.props.disable_resize_col = if val.bool_val != 0 { 1 } else { 0 },
                    9 => st.props.auto_extend = if val.bool_val != 0 { 1 } else { 0 },
                    _ => return None,
                }
                st.update_scrollbars();
                st.repaint();
                None
            })
            .flatten();
        if let Some((reg_id, name)) = rebind {
            data_src::reg_update_binding(reg_id, &name);
            let _ = ui_host::with_unit_state::<GridState, ()>(h_unit, KIND_GRID, |st| {
                st.update_scrollbars();
                st.repaint();
            });
        }
        0
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn get_all_property_data_grid(h_unit: HUnit) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        ui_host::with_unit_state::<GridState, Handle>(h_unit, KIND_GRID, |st| {
            let mut wr = PropWriter::new();
            st.props.save(&mut wr);
            wr.to_hglobal(None)
        })
        .unwrap_or(ptr::null_mut())
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn lang_cnv_grid(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    crate::types::catch_ffi_panic(ptr::null_mut(), || {
        if all_data_size.is_null() || fn_cnv.is_none() {
            return ptr::null_mut();
        }
        let mut p = GridProps::default();
        if !p.load(all_data, *all_data_size) {
            return ptr::null_mut();
        }
        apply_lang_cnv_string(&mut p.data_source_name, fn_cnv, param);
        let mut wr = PropWriter::new();
        p.save(&mut wr);
        wr.to_hglobal(Some(&mut *all_data_size))
    })
}

#[cfg(windows)]
pub(super) unsafe extern "system" fn is_need_this_key_grid(_h_unit: HUnit, key: Word) -> Bool {
    crate::types::catch_ffi_panic(0, || {
        let vk = key as u32;
        if matches!(
            vk,
            ds_w32::VK_LEFT
                | ds_w32::VK_RIGHT
                | ds_w32::VK_UP
                | ds_w32::VK_DOWN
                | ds_w32::VK_TAB
                | ds_w32::VK_RETURN
                | ds_w32::VK_ESCAPE
                | VK_HOME
                | VK_END
                | VK_PRIOR
                | VK_NEXT
        ) {
            1
        } else {
            0
        }
    })
}
