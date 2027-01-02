//! 窗口与控件相关 `NRS_*` 通知处理（仅非 `ert` 桌面窗口宿主模式编译）。

use crate::runtime::core_app::*;

pub(super) unsafe fn dispatch(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> Option<NotifyRet> {
    let ret = match msg {
        NotifySys::NRS_LOAD_WINFORM => {
            #[cfg(windows)]
            {
                if p1 == 0 {
                    return Some((!0usize) as NotifyRet);
                }
                #[repr(C)]
                struct LoadWinReq {
                    form_id: u32,
                    parent_hunit: HUnit,
                    mode: i32,
                }
                let req = &*(p1 as *const LoadWinReq);
                let parent_hwnd = if req.parent_hunit != 0 {
                    ui_host::get_hwnd_of_cwnd_object(req.parent_hunit)
                } else {
                    ptr::null_mut()
                };
                if create_form_win(req.form_id, 0, req.mode != 0, parent_hwnd) {
                    0
                } else {
                    !0usize
                }
            }
            #[cfg(not(windows))]
            {
                !0usize
            }
        }
        NotifySys::NRS_EVENT_NOTIFY => {
            if p1 != 0 {
                process_event1(&mut *(p1 as *mut EventNotify)) as NotifyRet
            } else {
                0
            }
        }
        NotifySys::NRS_EVENT_NOTIFY2 => {
            if p1 != 0 {
                process_event2(&mut *(p1 as *mut EventNotify2)) as NotifyRet
            } else {
                0
            }
        }
        NotifySys::NRS_DO_EVENTS_DISABLE_EVENT => {
            do_events();
            NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);
            0
        }
        NotifySys::NRS_DO_EVENTS_ENABLE_EVENT => {
            do_events();
            if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
                NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
            }
            0
        }
        NotifySys::NRS_GET_EVENT_SOURCE_ID => {
            if p1 != 0 {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if g.event_form_id != 0 {
                    let ids = p1 as *mut u32;
                    *ids = g.event_form_id;
                    *ids.add(1) = g.event_unit_id;
                    return Some(1);
                }
            }
            0
        }
        NotifySys::NRS_DO_EVENTS => {
            do_events();
            0
        }
        NotifySys::NRS_REGISTER_BACKPIC_CACHE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if !g.back_pic_caches.iter().any(|&(k, _)| k == p1) {
                g.back_pic_caches.push((p1, p2 != 0));
            }
            0
        }
        NotifySys::NRS_FREE_BACKPIC_CACHE => {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(pos) = g.back_pic_caches.iter().position(|&(k, _)| k == p1) {
                g.back_pic_caches.remove(pos);
            }
            0
        }
        NotifySys::NRS_IS_BACKPIC_CACHE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if g.back_pic_caches.iter().any(|&(k, _)| k == p1) { 1 } else { 0 }
        }
        NotifySys::NRS_GET_WINFORM_COUNT => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.len() as NotifyRet
        }
        NotifySys::NRS_GET_WINFORM_HWND => {
            #[cfg(windows)]
            {
                let h = {
                    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    g.forms.forms.get(p1).map(|f| f.main_hunit()).unwrap_or(0)
                };
                if h != 0 {
                    let w = ui_host::get_hwnd_of_cwnd_object(h);
                    if !w.is_null() && w32::IsWindow(w) != 0 {
                        return Some(w as NotifyRet);
                    }
                }
            }
            0
        }
        NotifySys::NRS_GET_BITMAP_DATA => {
            #[cfg(windows)]
            {
                win_sys::bitmap_to_hglobal_24bpp(p1 as *mut c_void) as NotifyRet
            }
            #[cfg(not(windows))]
            {
                0
            }
        }
        NotifySys::NRS_GET_MENU_ITEM_INFO => {
            if p1 != 0 {
                let q = &mut *(p1 as *mut MenuItemQuery);
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(form) = g.forms.find_form(q.form_id) {
                    if menu_runtime::query_menu_item(form, q) {
                        return Some(1);
                    }
                }
            }
            0
        }
        NotifySys::NRS_UNIT_DESTROIED => {
            if SKIP_UNIT_DESTROYED.load(Ordering::Acquire) {
                return Some(0);
            }
            let form_id = p1 as u32;
            let unit_id = p2 as u32;
            let mut modal_to_restore: Vec<(usize, bool)> = Vec::new();
            let mut should_post_quit = false;
            let mut closed_modal = false;
            {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(form) = g.forms.find_form_mut(form_id) {
                    let main_uid = form.main_unit_id();
                    if unit_id == 0 || unit_id == main_uid {
                        modal_to_restore = core::mem::take(&mut form.modal_disabled);
                        menu_runtime::destroy_accel(form.haccel);
                        form.haccel = 0;
                        for u in &mut form.units {
                            #[cfg(windows)]
                            form_archive::destroy_cursor_handle(u.hcursor);
                            u.hcursor = 0;
                        }
                        form.restore_template_snapshot();
                        if MODAL_FORM_ID.load(Ordering::Acquire) == form_id {
                            closed_modal = true;
                            MODAL_FORM_ID.store(0, Ordering::Release);
                        }
                    } else if let Some(u) = form.find_unit_mut(unit_id) {
                        if !u.is_menu {
                            #[cfg(windows)]
                            form_archive::destroy_cursor_handle(u.hcursor);
                            u.hcursor = 0;
                            u.hunit = 0;
                            #[cfg(feature = "win32-provider")]
                            if u.instance_root != 0 {
                                form.units.retain(|v| v.id != unit_id);
                            }
                            form.event_targets.retain(|&from, to| from != unit_id && *to != unit_id);
                        }
                    }
                }
                // Closing the last modal window already stops its nested loop.
                // A queued WM_QUIT would also stop the next dialog opened by the caller.
                if !closed_modal
                    && MSG_LOOP_ACTIVE.load(Ordering::Acquire)
                    && MODAL_FORM_ID.load(Ordering::Acquire) == 0
                    && !g.forms.has_live_window()
                {
                    should_post_quit = true;
                }
            }
            #[cfg(windows)]
            {
                for (oh, was_en) in modal_to_restore {
                    let w = oh as Handle;
                    if !w.is_null() && w32::IsWindow(w) != 0 && was_en {
                        w32::EnableWindow(w, 1);
                    }
                }
                if should_post_quit {
                    win_sys::PostQuitMessage(0);
                }
            }
            #[cfg(not(windows))]
            let _ = (modal_to_restore, should_post_quit);
            0
        }
        NotifySys::NRS_GET_UNIT_PTR | NotifySys::NRS_GET_AND_CHECK_UNIT_PTR => {
            let form_id = p1 as u32;
            let unit_id = p2 as u32;
            let hunit = {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.forms
                    .find_form(form_id)
                    .and_then(|f| f.find_unit(unit_id))
                    .filter(|u| !u.is_menu)
                    .map(|u| u.hunit)
                    .unwrap_or(0)
            };
            if hunit != 0 {
                return Some(hunit);
            }
            if msg == NotifySys::NRS_GET_AND_CHECK_UNIT_PTR {
                report_error("指定窗口或窗口组件不存在或尚未载入", 0, form_id, unit_id);
            }
            0
        }
        NotifySys::NRS_GET_UNIT_DATA_TYPE => {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms
                .find_form(p1 as u32)
                .and_then(|f| f.find_unit(p2 as u32))
                .map(|u| u.data_type() as NotifyRet)
                .unwrap_or(0)
        }
        NotifySys::NRS_SET_MENU_CHANGED => {
            #[cfg(windows)]
            {
                let pending = {
                    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    if let Some(form) = g.forms.find_form_mut(p1 as u32) {
                        if let Some(root) = form.units.first_mut() {
                            let fl = root.flags();
                            root.set_flags(fl | UNIT_FLAG_OWNER_DRAW_MENU);
                        }
                        let mw = ui_host::get_hwnd_of_cwnd_object(form.main_hunit());
                        menu_runtime::prepare_refresh_form_menu(form, mw)
                    } else {
                        None
                    }
                };
                if let Some(pending) = pending {
                    menu_runtime::apply_refresh_form_menu(pending);
                }
            }
            0
        }
        NotifySys::NRS_REFRESH_MENU => {
            #[cfg(windows)]
            {
                let pending = {
                    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    if let Some(form) = g.forms.find_form_mut(p1 as u32) {
                        let mw = ui_host::get_hwnd_of_cwnd_object(form.main_hunit());
                        menu_runtime::prepare_refresh_form_menu(form, mw)
                    } else {
                        None
                    }
                };
                if let Some(pending) = pending {
                    menu_runtime::apply_refresh_form_menu(pending);
                }
            }
            0
        }
        NotifySys::NRS_CHK_TAB_VISIBLE => {
            #[cfg(windows)]
            if p2 != 0 {
                let tab_snapshot = {
                    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    g.forms
                        .find_form(p1 as u32)
                        .and_then(|form| form.tab_children_snapshot(p2 as u32))
                };
                if let Some((tab_hwnd, children)) = tab_snapshot {
                    form_archive::apply_tab_visibility(tab_hwnd, &children);
                }
            }
            0
        }
        _ => return None,
    };
    Some(ret)
}
