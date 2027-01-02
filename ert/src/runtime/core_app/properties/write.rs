//! 窗口组件属性写入（`WriteProperty`）与需重绘控件的重建（`ReCreateUnit`）。

#[cfg(windows)]
use super::convert::prepare_write_property_value;
#[cfg(windows)]
use crate::runtime::core_app::*;

#[cfg(windows)]
fn recreate_unit(form_id: u32, unit_idx: usize) {
    let (unit_id, dt, h_old, is_tab, is_container, unit_name) = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(form) = g.forms.find_form(form_id) else {
            return;
        };
        let Some(u) = form.units.get(unit_idx) else {
            return;
        };
        let dt = u.data_type();
        let ti = get_lib_data_type_info_from_libs(&g.libraries, dt, None);
        if ti.is_null() {
            return;
        }
        let st = unsafe { (*ti).state };
        if (st.raw() & 0x10) != 0 {
            return;
        }
        (
            u.id,
            dt,
            u.hunit,
            st.contains(DataTypeState::TAB_UNIT),
            st.contains(DataTypeState::CONTAINER),
            u.name(),
        )
    };
    if h_old == 0 {
        return;
    }
    let old_hwnd = ui_host::get_hwnd_of_cwnd_object(h_old);
    if old_hwnd.is_null() || unsafe { w32::IsWindow(old_hwnd) == 0 } {
        return;
    }
    let ti = get_lib_data_type_info(dt, None);
    let Some(get_if) = (unsafe { (*ti).get_interface }) else {
        return;
    };
    let (Some(raw_create), Some(raw_get_all)) = (unsafe {
        (
            get_if(InterfaceId::CREATE_UNIT),
            get_if(InterfaceId::GET_ALL_PROPERTY_DATA),
        )
    }) else {
        return;
    };
    let pfn_create: PfnCreateUnit = unsafe { core::mem::transmute(raw_create) };
    let pfn_get_all: PfnGetAllPropertyData = unsafe { core::mem::transmute(raw_get_all) };

    let hglob = unsafe { pfn_get_all(h_old) };
    if hglob.is_null() {
        return;
    }

    let focus = unsafe { w32::GetFocus() };
    let was_focused = focus == old_hwnd;
    let mut rc = w32::RECT::default();
    unsafe { w32::GetWindowRect(old_hwnd, &mut rc) };
    let parent = unsafe { w32::GetParent(old_hwnd) };
    let ref_wnd = if !parent.is_null() {
        parent
    } else {
        unsafe { win_sys::GetDesktopWindow() }
    };
    unsafe {
        let _ = win_sys::MapWindowPoints(ptr::null_mut(), ref_wnd, &mut rc as *mut _ as *mut w32::POINT, 2);
    }
    let style = if unsafe { win_sys::IsWindowEnabled(old_hwnd) == 0 } {
        w32::WS_DISABLED
    } else {
        0
    };
    let ctrl_id = unsafe { win_sys::GetDlgCtrlID(old_hwnd) as u32 };
    let was_visible = unsafe { (win_sys::get_window_style(old_hwnd) & w32::WS_VISIBLE) != 0 };
    let prev_tab_sel = if is_tab {
        unsafe { w32::SendMessageW(old_hwnd, 0x130B, 0, 0) }
    } else {
        0
    };

    let data_size = unsafe { win_sys::GlobalSize(hglob) };
    let locked = unsafe { win_sys::GlobalLock(hglob) as *mut u8 };
    let h_new = if !locked.is_null() {
        let h = unsafe {
            pfn_create(
                locked,
                data_size as i32,
                style,
                parent,
                ctrl_id,
                ptr::null_mut(),
                rc.left,
                rc.top,
                rc.right - rc.left,
                rc.bottom - rc.top,
                form_id,
                unit_id,
                ptr::null_mut(),
                0,
            )
        };
        unsafe {
            let _ = win_sys::GlobalUnlock(hglob);
        }
        h
    } else {
        0
    };
    unsafe {
        let _ = win_sys::GlobalFree(hglob);
    }

    if h_new == 0 {
        return;
    }
    let new_hwnd = ui_host::get_hwnd_of_cwnd_object(h_new);
    if new_hwnd.is_null() || unsafe { w32::IsWindow(new_hwnd) == 0 } {
        return;
    }

    if is_container {
        let mut children = Vec::new();
        let mut ch = unsafe { win_sys::GetTopWindow(old_hwnd) };
        while !ch.is_null() {
            children.push(ch);
            ch = unsafe { win_sys::GetWindow(ch, 2) }; // GW_HWNDNEXT
        }
        for c in children.into_iter().rev() {
            unsafe {
                w32::SetParent(c, new_hwnd);
            }
        }
    }

    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(form) = g.forms.find_form_mut(form_id) {
            if let Some(u) = form.units.get_mut(unit_idx) {
                u.hunit = h_new;
            }
        }
    }

    unsafe {
        crate::types::data_src::register_unit_name(form_id, unit_id, &unit_name);
        w32::SendMessageW(new_hwnd, 0x806F, 0, 0);
        w32::SendMessageW(new_hwnd, 0x8076, 0, 0);
        if was_visible {
            w32::ShowWindow(new_hwnd, w32::SW_SHOWNA);
        }
        if is_tab {
            w32::SendMessageW(new_hwnd, 0x130C, prev_tab_sel as usize, 0);
        }
    }
    if is_tab {
        let tab_snapshot = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms
                .find_form(form_id)
                .and_then(|form| form.tab_children_snapshot(unit_id))
        };
        if let Some((tab_hwnd, children)) = tab_snapshot {
            form_archive::apply_tab_visibility(tab_hwnd, &children);
        }
    }

    let prev_skip = SKIP_UNIT_DESTROYED.swap(true, Ordering::AcqRel);
    let _ = ui_host::delete_cwnd_object(h_old, 0);
    SKIP_UNIT_DESTROYED.store(prev_skip, Ordering::Release);

    if was_focused {
        unsafe {
            let _ = w32::SetFocus(new_hwnd);
        }
    }
}

pub fn write_property(form_id: u32, unit_id: u32, prop_index: i32, arg: i32, bits: u64) {
    #[cfg(not(windows))]
    {
        let _ = (form_id, unit_id, prop_index, arg, bits);
    }
    #[cfg(windows)]
    {
        let val1 = bits as usize;

        // 1. Check menu item writes & standard props 0..7 under lock.
        enum WriteAction {
            Done,
            RefreshMenu(menu_runtime::PendingMenuRefresh),
            MoveOrSize { hwnd: Handle, val: i32, is_pos: bool },
            ShowMain,
            ShowChild { hwnd: Handle, show: bool },
            ShowChildIfOnTab { hwnd: Handle, tab_owners: Vec<(Handle, u32)> },
            EnableChild { hwnd: Handle, enable: bool },
            RefreshCursor,
            TypeProp { dt: DataType, hunit: HUnit },
        }

        let action = {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            let Some(form) = g.forms.find_form_mut(form_id) else {
                drop(g);
                report_error("未载入欲访问窗口组件所在的窗口", 0, form_id, unit_id);
                return;
            };
            let main_hunit = form.main_hunit();
            let main_uid = form.main_unit_id();
            let Some(unit_idx) = form.find_unit_index(unit_id) else {
                return;
            };

            if form.units[unit_idx].is_menu {
                let mut changed = false;
                match prop_index {
                    0 => {
                        let new_bytes = if val1 != 0 {
                            unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                        } else {
                            b""
                        };
                        if form.units[unit_idx].menu_caption_bytes() != new_bytes {
                            form.units[unit_idx].set_menu_caption_bytes(new_bytes);
                            changed = true;
                        }
                    }
                    1 | 2 | 3 => {
                        let old = form.units[unit_idx].flags();
                        let set = val1 != 0;
                        let new = match prop_index {
                            1 => if set { old | MENU_FLAG_CHECKED } else { old & !MENU_FLAG_CHECKED },
                            2 => if set { old | MENU_FLAG_DISABLED } else { old & !MENU_FLAG_DISABLED },
                            _ => if set { old & !MENU_FLAG_HIDDEN } else { old | MENU_FLAG_HIDDEN },
                        };
                        if new != old {
                            form.units[unit_idx].set_flags(new);
                            changed = true;
                        }
                    }
                    _ => {}
                }
                if changed {
                    let mw = ui_host::get_hwnd_of_cwnd_object(main_hunit);
                    if let Some(pending) = menu_runtime::prepare_refresh_form_menu(form, mw) {
                        WriteAction::RefreshMenu(pending)
                    } else {
                        WriteAction::Done
                    }
                } else {
                    WriteAction::Done
                }
            } else if prop_index >= 8 {
                WriteAction::TypeProp {
                    dt: form.units[unit_idx].data_type(),
                    hunit: form.units[unit_idx].hunit,
                }
            } else {
                let u_hunit = form.units[unit_idx].hunit;
                let u_dt = form.units[unit_idx].data_type();
                let hwnd = if u_hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(u_hunit)
                } else {
                    ptr::null_mut()
                };
                let alive = !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 };
                match prop_index {
                    0 | 1 => {
                        let v = (val1 as i32).clamp(-32627, 32627);
                        form.units[unit_idx].set_rect_field(if prop_index == 0 { 0x04 } else { 0x08 }, v);
                        if alive {
                            WriteAction::MoveOrSize { hwnd, val: v, is_pos: true }
                        } else {
                            WriteAction::Done
                        }
                    }
                    2 | 3 => {
                        let v = (val1 as i32).clamp(0, 32627);
                        form.units[unit_idx].set_rect_field(if prop_index == 2 { 0x0C } else { 0x10 }, v);
                        if alive {
                            WriteAction::MoveOrSize { hwnd, val: v, is_pos: false }
                        } else {
                            WriteAction::Done
                        }
                    }
                    4 => {
                        let new_tag = if val1 != 0 {
                            unsafe { CStr::from_ptr(val1 as *const c_char).to_bytes() }
                        } else {
                            b""
                        };
                        form.units[unit_idx].set_tag_bytes(new_tag);
                        WriteAction::Done
                    }
                    5 => {
                        let old = form.units[unit_idx].flags();
                        let show = val1 != 0;
                        form.units[unit_idx].set_flags(if show {
                            old | UNIT_FLAG_VISIBLE
                        } else {
                            old & !UNIT_FLAG_VISIBLE
                        });
                        if !alive {
                            WriteAction::Done
                        } else if show {
                            if unit_id == 0 || unit_id == main_uid {
                                WriteAction::ShowMain
                            } else {
                                let tab_owners = form.tab_owners_of_unit(form.units[unit_idx].id);
                                let ti = get_lib_data_type_info_from_libs(&g.libraries, u_dt, None);
                                let is_fp = !ti.is_null()
                                    && unsafe { (*ti).state.contains(DataTypeState::FUNCTION_PROVIDER) };
                                if !is_fp {
                                    if tab_owners.is_empty() {
                                        WriteAction::ShowChild { hwnd, show: true }
                                    } else {
                                        WriteAction::ShowChildIfOnTab { hwnd, tab_owners }
                                    }
                                } else {
                                    WriteAction::Done
                                }
                            }
                        } else {
                            WriteAction::ShowChild { hwnd, show: false }
                        }
                    }
                    6 => {
                        let old = form.units[unit_idx].flags();
                        let disabled = val1 != 0;
                        form.units[unit_idx].set_flags(if disabled {
                            old | UNIT_FLAG_DISABLED
                        } else {
                            old & !UNIT_FLAG_DISABLED
                        });
                        if alive {
                            WriteAction::EnableChild { hwnd, enable: !disabled }
                        } else {
                            WriteAction::Done
                        }
                    }
                    7 => {
                        let mut cur_bytes = Vec::new();
                        if val1 != 0 {
                            let hdr = val1 as *const u32;
                            let sz = unsafe { *hdr.add(1) as usize };
                            if sz > 0 {
                                let src = unsafe { core::slice::from_raw_parts((val1 as *const u8).add(8), sz) };
                                cur_bytes.extend_from_slice(src);
                                if cur_bytes.len() >= 4 {
                                    let idx = i32::from_le_bytes([
                                        cur_bytes[0],
                                        cur_bytes[1],
                                        cur_bytes[2],
                                        cur_bytes[3],
                                    ]);
                                    cur_bytes[..4].copy_from_slice(
                                        &form_archive::cursor_index_to_win_id(idx).to_le_bytes(),
                                    );
                                }
                            }
                        }
                        form_archive::destroy_cursor_handle(form.units[unit_idx].hcursor);
                        form.units[unit_idx].hcursor = if !cur_bytes.is_empty() {
                            form_archive::create_cursor_from_data(&cur_bytes)
                        } else {
                            0
                        };
                        form.units[unit_idx].set_cursor_data(&cur_bytes);
                        if alive {
                            WriteAction::RefreshCursor
                        } else {
                            WriteAction::Done
                        }
                    }
                    _ => WriteAction::Done,
                }
            }
        };

        match action {
            WriteAction::Done => {}
            WriteAction::RefreshMenu(pending) => menu_runtime::apply_refresh_form_menu(pending),
            WriteAction::MoveOrSize { hwnd, val, is_pos } => {
                let mut rc = w32::RECT::default();
                unsafe { w32::GetWindowRect(hwnd, &mut rc) };
                if is_pos {
                    let parent = unsafe { w32::GetParent(hwnd) };
                    let is_popup = unsafe {
                        (win_sys::get_window_style(hwnd) & w32::WS_POPUP) != 0
                    };
                    if !parent.is_null() && !is_popup {
                        unsafe {
                            let _ = win_sys::MapWindowPoints(
                                ptr::null_mut(),
                                parent,
                                &mut rc as *mut _ as *mut w32::POINT,
                                2,
                            );
                        }
                    }
                    let nx = if prop_index == 0 { val } else { rc.left };
                    let ny = if prop_index == 1 { val } else { rc.top };
                    unsafe {
                        w32::MoveWindow(hwnd, nx, ny, rc.right - rc.left, rc.bottom - rc.top, 1);
                    }
                } else {
                    let nw = if prop_index == 2 { val } else { rc.right - rc.left };
                    let nh = if prop_index == 3 { val } else { rc.bottom - rc.top };
                    unsafe {
                        w32::SetWindowPos(hwnd, ptr::null_mut(), 0, 0, nw, nh, 0x0016);
                    }
                }
            }
            WriteAction::ShowMain => show_form_window(form_id, false),
            WriteAction::ShowChild { hwnd, show } => unsafe {
                w32::ShowWindow(hwnd, if show { w32::SW_SHOW } else { w32::SW_HIDE });
            },
            WriteAction::ShowChildIfOnTab { hwnd, tab_owners } => {
                if form_archive::eval_on_selected_tab(&tab_owners) {
                    unsafe {
                        w32::ShowWindow(hwnd, w32::SW_SHOW);
                    }
                }
            }
            WriteAction::EnableChild { hwnd, enable } => unsafe {
                w32::EnableWindow(hwnd, if enable { 1 } else { 0 });
            },
            WriteAction::RefreshCursor => {
                let mut pt = w32::POINT::default();
                unsafe {
                    if w32::GetCursorPos(&mut pt) != 0 {
                        let _ = win_sys::SetCursorPos(pt.x, pt.y);
                    }
                }
            }
            WriteAction::TypeProp { dt, hunit } => {
                let ti = get_lib_data_type_info(dt, None);
                if ti.is_null() {
                    return;
                }
                let info = unsafe { &*ti };
                if info.property_begin.is_null() || prop_index >= info.property_count {
                    return;
                }
                let hwnd = if hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(hunit)
                } else {
                    ptr::null_mut()
                };
                if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
                    report_error("修改组件属性时发现指定窗口尚未载入", 0, form_id, unit_id);
                    return;
                }
                let prop = unsafe { &*info.property_begin.add(prop_index as usize) };
                let mut val = UnitPropertyValue::zeroed();
                let mut tmp_buf: Vec<u8> = Vec::new();
                let mut lf_storage = win_sys::LogFontA::default();

                prepare_write_property_value(
                    info,
                    prop,
                    hunit,
                    prop_index,
                    arg,
                    bits,
                    &mut val,
                    &mut tmp_buf,
                    &mut lf_storage,
                );

                let mut need_recreate = false;
                if let Some(get_if) = info.get_interface {
                    if let Some(raw_notify) = unsafe { get_if(InterfaceId::NOTIFY_PROPERTY_CHANGED) } {
                        let pfn: PfnNotifyPropertyChanged = unsafe { core::mem::transmute(raw_notify) };
                        need_recreate =
                            unsafe { pfn(hunit, prop_index - 8, &mut val, ptr::null_mut()) != 0 };
                    }
                }

                if need_recreate && unsafe { w32::IsWindow(hwnd) != 0 } {
                    let edit_idx = {
                        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                        g.forms.find_form(form_id).and_then(|f| {
                            f.find_unit_index(unit_id)
                                .filter(|&idx| idx != 0)
                                .or_else(|| f.find_unit_index_by_hwnd(hwnd, false))
                        })
                    };
                    if let Some(idx) = edit_idx {
                        do_events();
                        NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
                        recreate_unit(form_id, idx);
                        do_events();
                        if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
                            NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
                        }
                    }
                }
            }
        }
    }
}
