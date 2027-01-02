use super::*;

// 7. Window Loading, Modal Handling, Message Loop & DoEvents

#[cfg(windows)]
pub(super) fn resolve_create_unit_fn(dt: DataType) -> Option<(PfnCreateUnit, DataTypeState)> {
    let ti = get_lib_data_type_info(dt, None);
    if ti.is_null() {
        return None;
    }
    let info = unsafe { &*ti };
    let get_if = info.get_interface?;
    let raw = unsafe { get_if(InterfaceId::CREATE_UNIT) }?;
    let pfn: PfnCreateUnit = unsafe { core::mem::transmute(raw) };
    Some((pfn, info.state))
}

#[cfg(windows)]
pub fn show_form_window(form_id: u32, force_normal: bool) {
    let (h_main, main_unit_id, run_mode) = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(f) = g.forms.find_form(form_id) else {
            return;
        };
        (f.main_hunit(), f.main_unit_id(), g.run_mode)
    };
    if h_main == 0 {
        return;
    }
    let hwnd = ui_host::get_hwnd_of_cwnd_object(h_main);
    if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
        return;
    }
    let show_cmd = if force_normal || run_mode == 0 {
        w32::SW_SHOW
    } else {
        let style = unsafe { win_sys::get_window_style(hwnd) };
        if (style & w32::WS_MAXIMIZE) != 0 {
            win_sys::SW_SHOWMAXIMIZED
        } else if (style & w32::WS_MINIMIZE) != 0 {
            w32::SW_SHOWMINIMIZED
        } else {
            w32::SW_SHOW
        }
    };
    unsafe {
        w32::ShowWindow(hwnd, show_cmd);
        w32::UpdateWindow(hwnd);
    }

    // Fire `-7` (获得焦点) on whichever unit currently holds focus inside the newly shown form.
    let focus = unsafe { w32::GetFocus() };
    if !focus.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
        let target_unit_id = if focus == hwnd {
            Some(main_unit_id)
        } else if unsafe { w32::IsChild(hwnd, focus) != 0 } {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.find_form(form_id).and_then(|f| {
                f.find_unit_index_by_hwnd(focus, false)
                    .map(|idx| f.units[idx].id)
            })
        } else {
            None
        };
        if let Some(uid) = target_unit_id {
            let mut evt = EventNotify::new(form_id, uid, -7);
            let _ = process_event1(&mut evt);
        }
    }
}

/// Instantiates a form and all its child units (`_CreateWin` replacement, pure Rust + Win32).
#[cfg(windows)]
pub fn create_form_win(form_id: u32, a2: i32, modal: bool, parent_hwnd: Handle) -> bool {
    // 1. Check if already created; if so, restore/activate AFTER releasing app_state().
    let existing_hwnd: Option<Handle> = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(form) = g.forms.find_form(form_id) else {
            return false;
        };
        if form.units.is_empty() {
            return false;
        }
        if a2 == 0 {
            let old_hunit = form.main_hunit();
            if old_hunit != 0 {
                let old_hwnd = ui_host::get_hwnd_of_cwnd_object(old_hunit);
                if !old_hwnd.is_null() && unsafe { w32::IsWindow(old_hwnd) != 0 } {
                    Some(old_hwnd)
                } else {
                    None
                }
            } else {
                None
            }
        } else {
            None
        }
    };
    if let Some(old_hwnd) = existing_hwnd {
        unsafe {
            if win_sys::IsIconic(old_hwnd) != 0 {
                w32::ShowWindow(old_hwnd, w32::SW_RESTORE);
            } else {
                let _ = win_sys::SetActiveWindow(old_hwnd);
            }
        }
        return true;
    }

    let eff_parent = if modal {
        ptr::null_mut()
    } else if !parent_hwnd.is_null() && unsafe { w32::IsWindow(parent_hwnd) == 0 } {
        return false;
    } else {
        parent_hwnd
    };

    do_events();
    NO_EVENT_DEPTH.fetch_add(1, Ordering::AcqRel);

    // 2. Snapshot template, build menu + accel, extract unit creation plan.
    struct UnitBuildItem {
        idx: usize,
        unit_id: u32,
        dt: DataType,
        rect: (i32, i32, i32, i32),
        flags: u32,
        parent_id: u32,
        child_ids: Vec<u32>,
        cursor_data: Vec<u8>,
        props: Vec<u8>,
    }

    let (hmenu_raw, haccel_raw, items) = {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        let Some(form) = g.forms.find_form_mut(form_id) else {
            NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
            return false;
        };
        form.save_template_snapshot();
        form.is_modal = modal;
        form.show_flag = a2;
        let (hm, ha) = menu_runtime::build_form_menu(form);
        menu_runtime::destroy_accel(form.haccel);
        form.haccel = ha;

        let mut list = Vec::new();
        let n = form.units.len();
        // Order: index 0 (main form) first, then containers before their children while
        // creating siblings in reverse `form.units` order (`n - 1` down to `1`).
        // `form.units` stores controls front-to-back in Z-order (`1` topmost, `n - 1` bottommost),
        // matching original `krnln.fne` `_CreateWin` and the IDE designer loader: base/host
        // controls placed at the back (such as Exui `窗口EX`) must initialize before siblings so
        // they bind to the form window as the root host instead of being hijacked by a front
        // sibling control. Creating each unit directly with its real parent HWND also ensures
        // third-party FNE controls that subclass `parent` inside CreateUnit (e.g., SuperBtn/
        // RichEdit/third-party Win32 controls inside ShapeBox/Tab/GroupBox) receive
        // WM_COMMAND/WM_NOTIFY immediately without losing them across SetParent.
        let mut order = Vec::with_capacity(n);
        if n > 0 {
            order.push(0usize);
            let mut id_to_idx = std::collections::HashMap::with_capacity(n);
            for (idx, u) in form.units.iter().enumerate() {
                if !u.is_menu {
                    id_to_idx.insert(u.id, idx);
                }
            }
            let mut depth_cache = vec![u32::MAX; n];
            depth_cache[0] = 0;
            for i in 1..n {
                if form.units[i].is_menu {
                    continue;
                }
                let mut cur = i;
                let mut steps = 0u32;
                let mut depth = 1u32;
                while steps < n as u32 {
                    let pid = form.units[cur].parent_id();
                    if pid == 0 {
                        break;
                    }
                    let Some(&pidx) = id_to_idx.get(&pid) else {
                        break;
                    };
                    if pidx == 0 || pidx == cur {
                        break;
                    }
                    if depth_cache[pidx] != u32::MAX {
                        depth += depth_cache[pidx];
                        break;
                    }
                    depth += 1;
                    cur = pidx;
                    steps += 1;
                }
                depth_cache[i] = depth;
            }
            let mut children: Vec<usize> = (1..n).filter(|&i| !form.units[i].is_menu).collect();
            children.sort_by_key(|&i| (depth_cache[i], core::cmp::Reverse(i)));
            order.extend(children);
        }
        for idx in order {
            let u = &form.units[idx];
            if u.is_menu {
                continue;
            }
            list.push(UnitBuildItem {
                idx,
                unit_id: u.id,
                dt: u.data_type(),
                rect: u.rect(),
                flags: u.flags(),
                parent_id: u.parent_id(),
                child_ids: u.child_ids(),
                cursor_data: u.cursor_data().to_vec(),
                props: u.props_bytes().to_vec(),
            });
        }
        (hm, ha, list)
    };

    // 3. Create main window and every child unit (outside mutex!).
    let mut created: Vec<(usize, u32, HUnit, bool, bool, u32, Vec<u32>, Vec<u8>)> = Vec::new();
    let mut created_hwnds: std::collections::HashMap<u32, Handle> = std::collections::HashMap::new();
    let mut main_hunit: HUnit = 0;
    let mut main_hwnd: Handle = ptr::null_mut();
    let mut child_ctrl_id: u32 = 100;
    let mut menu_owned_by_us = hmenu_raw;
    let mut failed = false;

    for mut item in items {
        let Some((pfn_create, dt_state)) = resolve_create_unit_fn(item.dt) else {
            failed = true;
            break;
        };
        let is_func_provider = dt_state.contains(DataTypeState::FUNCTION_PROVIDER);
        let is_tab_unit = dt_state.contains(DataTypeState::TAB_UNIT);
        let mut vis = if is_func_provider {
            false
        } else if a2 != 0 && item.idx == 0 {
            true
        } else {
            (item.flags & UNIT_FLAG_VISIBLE) != 0
        };
        let mut style: u32 = if item.idx != 0 {
            w32::WS_CLIPSIBLINGS
        } else {
            0
        };
        if !is_func_provider && !(a2 != 0 && item.idx == 0) && (item.flags & UNIT_FLAG_DISABLED) != 0
        {
            style |= w32::WS_DISABLED;
        }
        if (item.flags & UNIT_FLAG_TABSTOP) != 0 {
            style |= w32::WS_TABSTOP;
        }

        let props_ptr = if item.props.is_empty() {
            ptr::null_mut()
        } else {
            item.props.as_mut_ptr()
        };
        let props_len = item.props.len() as i32;

        let hnew = if item.idx == 0 {
            let h = unsafe {
                pfn_create(
                    props_ptr,
                    props_len,
                    style,
                    eff_parent,
                    0,
                    menu_owned_by_us as Handle,
                    item.rect.0,
                    item.rect.1,
                    item.rect.2,
                    item.rect.3,
                    form_id,
                    item.unit_id,
                    ptr::null_mut(),
                    0,
                )
            };
            menu_owned_by_us = 0; // transferred to window (or destroyed on failure inside window::create)
            if h == 0 {
                failed = true;
                break;
            }
            let hwnd = ui_host::get_hwnd_of_cwnd_object(h);
            if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
                let _ = ui_host::delete_cwnd_object(h, 0);
                failed = true;
                break;
            }
            main_hunit = h;
            main_hwnd = hwnd;
            created_hwnds.insert(item.unit_id, hwnd);
            h
        } else {
            let cid = child_ctrl_id;
            child_ctrl_id += 10;
            let initial_parent = if item.parent_id != 0 {
                created_hwnds
                    .get(&item.parent_id)
                    .copied()
                    .filter(|&w| !w.is_null() && unsafe { w32::IsWindow(w) != 0 })
                    .unwrap_or(main_hwnd)
            } else {
                main_hwnd
            };
            let h = unsafe {
                pfn_create(
                    props_ptr,
                    props_len,
                    style,
                    initial_parent,
                    cid,
                    ptr::null_mut(),
                    item.rect.0,
                    item.rect.1,
                    item.rect.2,
                    item.rect.3,
                    form_id,
                    item.unit_id,
                    ptr::null_mut(),
                    0,
                )
            };
            if h == 0 {
                failed = true;
                break;
            }
            let hwnd = ui_host::get_hwnd_of_cwnd_object(h);
            if !hwnd.is_null() && unsafe { w32::IsWindow(hwnd) != 0 } {
                created_hwnds.insert(item.unit_id, hwnd);
            }
            h
        };

        if item.idx == 0 || dt_state.contains(DataTypeState::CONTAINER) {
            ui_host::set_unit_is_container(hnew, true);
        }

        // Publish each created unit handle immediately (matching original `krnln.fne`) so
        // subsequent child `CreateUnit` callbacks can query `NRS_GET_UNIT_PTR` /
        // `NRS_GET_WINFORM_HWND` while keeping the mutex unlocked during `CreateUnit`.
        {
            let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            if let Some(form) = g.forms.find_form_mut(form_id) {
                if let Some(u) = form.units.get_mut(item.idx) {
                    if u.id == item.unit_id {
                        u.hunit = hnew;
                    }
                }
            }
        }

        if item.idx == 0 && (item.flags & UNIT_FLAG_VISIBLE) != 0 {
            vis = true;
        }
        created.push((
            item.idx,
            item.unit_id,
            hnew,
            vis,
            is_tab_unit,
            item.parent_id,
            item.child_ids,
            item.cursor_data,
        ));
    }

    if failed || main_hunit == 0 {
        SKIP_UNIT_DESTROYED.store(true, Ordering::Release);
        for (_, _, h, _, _, _, _, _) in created.into_iter().rev() {
            let _ = ui_host::delete_cwnd_object(h, 0);
        }
        if menu_owned_by_us != 0 {
            unsafe { w32::DestroyMenu(menu_owned_by_us as Handle) };
        }
        menu_runtime::destroy_accel(haccel_raw);
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(f) = g.forms.find_form_mut(form_id) {
            f.haccel = 0;
            f.restore_template_snapshot();
        }
        SKIP_UNIT_DESTROYED.store(false, Ordering::Release);
        NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
        return false;
    }

    // 4. Commit HUNIT & HCURSOR slots into FormStore.
    {
        let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        if let Some(form) = g.forms.find_form_mut(form_id) {
            for &(idx, _, hnew, _, _, _, _, ref cur_data) in &created {
                if let Some(u) = form.units.get_mut(idx) {
                    u.hunit = hnew;
                    form_archive::destroy_cursor_handle(u.hcursor);
                    u.hcursor = if !cur_data.is_empty() {
                        form_archive::create_cursor_from_data(cur_data)
                    } else {
                        0
                    };
                }
            }
        }
    }

    // 5. Reparent nested children (containers / tabs) + hide inactive tab pages.
    let mut vis_map: std::collections::HashMap<u32, bool> =
        created.iter().map(|c| (c.1, c.3)).collect();
    let hunit_map: std::collections::HashMap<u32, HUnit> =
        created.iter().map(|c| (c.1, c.2)).collect();

    for &(_, uid, h, _, is_tab, parent_id, ref child_ids, _) in created.iter().skip(1) {
        let target_parent = if parent_id != 0 {
            hunit_map.get(&parent_id).copied().unwrap_or(main_hunit)
        } else {
            main_hunit
        };
        let child_hwnd = ui_host::get_hwnd_of_cwnd_object(h);
        let parent_w = ui_host::get_hwnd_of_cwnd_object(target_parent);
        if !child_hwnd.is_null() && !parent_w.is_null() && target_parent != main_hunit {
            let cur_parent = unsafe { w32::GetParent(child_hwnd) };
            if cur_parent != parent_w {
                unsafe {
                    w32::SetParent(child_hwnd, parent_w);
                }
                ui_host::check_parent_change_for_hwnd(child_hwnd);
            }
        }
        // Tab (`选择夹`) initial page 0 visible; items after first `0` separator hidden.
        if is_tab {
            let mut saw_zero = false;
            for &cid in child_ids {
                if cid == 0 {
                    saw_zero = true;
                } else if saw_zero {
                    vis_map.insert(cid, false);
                }
            }
        }
        let _ = uid;
    }

    // 5b. Restore Win32 child Z-order (and Tab order) to match `form.units` front-to-back order
    // (`idx = 1` topmost, `idx = n - 1` bottommost), matching original `krnln.fne`.
    // Because creation ran in reverse sibling order, Win32 placed earlier-created siblings on top.
    // This runs before `0x806F` so third-party controls (e.g. Exui `EnumChildWindows` inside
    // `0x806F`) observe the exact design-time Win32 Z-order.
    {
        let mut z_order: Vec<(usize, HUnit)> = created
            .iter()
            .skip(1)
            .map(|&(idx, _, h, _, _, _, _, _)| (idx, h))
            .collect();
        z_order.sort_unstable_by_key(|&(idx, _)| idx);
        let mut prev_by_parent: std::collections::HashMap<usize, Handle> =
            std::collections::HashMap::new();
        for (_, h) in z_order {
            let child_hwnd = ui_host::get_hwnd_of_cwnd_object(h);
            if child_hwnd.is_null()
                || child_hwnd == main_hwnd
                || unsafe { w32::IsWindow(child_hwnd) == 0 }
                || (unsafe { win_sys::get_window_style(child_hwnd) } & w32::WS_CHILD) == 0
            {
                continue;
            }
            let parent = unsafe { w32::GetParent(child_hwnd) };
            if parent.is_null() || unsafe { w32::IsWindow(parent) == 0 } {
                continue;
            }
            let insert_after = prev_by_parent
                .get(&(parent as usize))
                .copied()
                .unwrap_or(w32::HWND_TOP);
            unsafe {
                w32::SetWindowPos(
                    child_hwnd,
                    insert_after,
                    0,
                    0,
                    0,
                    0,
                    w32::SWP_NOSIZE | w32::SWP_NOMOVE | w32::SWP_NOACTIVATE,
                );
            }
            prev_by_parent.insert(parent as usize, child_hwnd);
        }
    }

    let unit_names = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.forms.find_form(form_id).map_or_else(Vec::new, |form| {
            created.iter().filter_map(|&(idx, id, _, _, _, _, _, _)| {
                form.units.get(idx).map(|unit| (id, unit.name()))
            }).collect()
        })
    };
    for (id, name) in unit_names {
        crate::types::data_src::register_unit_name(form_id, id, &name);
    }

    // 6. Send 0x806F to all units in descending `form.units` index order (`n - 1` down to `0`),
    // matching original `krnln.fne`, then 0x8004 to main form.
    let mut desc_units: Vec<(usize, HUnit)> = created
        .iter()
        .map(|&(idx, _, h, _, _, _, _, _)| (idx, h))
        .collect();
    desc_units.sort_unstable_by_key(|&(idx, _)| core::cmp::Reverse(idx));
    for &(_, h) in &desc_units {
        let w = ui_host::get_hwnd_of_cwnd_object(h);
        if !w.is_null() && unsafe { w32::IsWindow(w) != 0 } {
            unsafe {
                w32::SendMessageW(w, 0x806F, 0, 0);
            }
        }
    }
    if unsafe { w32::IsWindow(main_hwnd) != 0 } {
        unsafe {
            w32::SendMessageW(main_hwnd, 0x8004, 0, 0);
        }
    }

    // 7. Show/hide child controls according to vis_map.
    for &(_, uid, h, _, _, _, _, _) in created.iter().skip(1) {
        let w = ui_host::get_hwnd_of_cwnd_object(h);
        if !w.is_null() && unsafe { w32::IsWindow(w) != 0 } {
            let show = vis_map.get(&uid).copied().unwrap_or(false);
            unsafe {
                w32::ShowWindow(w, if show { w32::SW_SHOWNA } else { w32::SW_HIDE });
            }
        }
    }

    // Re-enable events before firing lifecycle events.
    do_events();
    if NO_EVENT_DEPTH.load(Ordering::Acquire) > 0 {
        NO_EVENT_DEPTH.fetch_sub(1, Ordering::AcqRel);
    }

    // 8. Fire main window events: 0 (创建完毕), 3 (位置被改变), 4 (尺寸被改变).
    let main_uid = created[0].1;
    let main_vis = vis_map.get(&main_uid).copied().unwrap_or(false);
    let mut evt = EventNotify::new(form_id, main_uid, 0);
    let _ = process_event1(&mut evt);

    if unsafe { w32::IsWindow(main_hwnd) != 0 } {
        evt.event_index = 3;
        let _ = process_event1(&mut evt);
    }
    if unsafe { w32::IsWindow(main_hwnd) != 0 } {
        evt.event_index = 4;
        let _ = process_event1(&mut evt);
    }

    if unsafe { w32::IsWindow(main_hwnd) != 0 } {
        if main_vis {
            show_form_window(form_id, a2 != 0);
        }
        // Modal: disable other top-level forms and run nested modal message loop if visible.
        // The creation handler may show a form that was initially hidden.
        // Only disable other forms when this modal window is actually visible.
        if modal && unsafe { w32::IsWindowVisible(main_hwnd) != 0 } {
            let others = {
                let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                g.forms.live_top_level_hwnds(form_id)
            };
            let mut disabled = Vec::new();
            for (_, oh) in others {
                if unsafe { w32::GetParent(oh).is_null() } {
                    let was_en = unsafe { win_sys::IsWindowEnabled(oh) != 0 };
                    disabled.push((oh as usize, was_en));
                    unsafe {
                        w32::EnableWindow(oh, 0);
                    }
                }
            }
            {
                let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                if let Some(f) = g.forms.find_form_mut(form_id) {
                    f.modal_disabled = disabled;
                }
            }
        }

        // Send 0x8076 post-show refresh in descending `form.units` index order, preserving focus.
        let prev_focus = unsafe { w32::GetFocus() };
        for &(_, h) in &desc_units {
            let w = ui_host::get_hwnd_of_cwnd_object(h);
            if !w.is_null() && unsafe { w32::IsWindow(w) != 0 } {
                unsafe {
                    w32::SendMessageW(w, 0x8076, 0, 0);
                }
            }
        }
        if !prev_focus.is_null()
            && unsafe { w32::IsWindow(prev_focus) != 0 && w32::GetFocus() != prev_focus }
        {
            unsafe {
                let _ = w32::SetFocus(prev_focus);
            }
        }

        // If modal and visible, enter nested modal loop until this form closes!
        if modal && unsafe { w32::IsWindowVisible(main_hwnd) != 0 } {
            let prev_modal = MODAL_FORM_ID.swap(form_id, Ordering::AcqRel);
            message_loop(true);
            MODAL_FORM_ID.store(prev_modal, Ordering::Release);
        }
    }

    true
}

#[cfg(not(windows))]
pub fn create_form_win(_form_id: u32, _a2: i32, _modal: bool, _parent_hwnd: Handle) -> bool {
    false
}

pub fn load_begin_win(form_id: u32) {
    if !create_form_win(form_id, 0, false, ptr::null_mut()) {
        report_error("载入启动窗口失败", 0, form_id, 0);
    }
}

/// Redirects `WM_MOUSEWHEEL` from the focused window to the visible, enabled,
/// same-thread window under the cursor when both share the same top-level root
/// window and no mouse capture is active.
#[cfg(windows)]
pub(super) fn redirect_mouse_wheel_to_hovered(msg: &mut win_sys::Msg) {
    if msg.message != w32::WM_MOUSEWHEEL || msg.hwnd.is_null() {
        return;
    }
    unsafe {
        if !w32::GetCapture().is_null() {
            return;
        }
        let x = (msg.lparam as u16) as i16 as i32;
        let y = ((msg.lparam >> 16) as u16) as i16 as i32;
        let hovered = w32::WindowFromPoint(w32::POINT { x, y });
        if hovered.is_null() || hovered == msg.hwnd {
            return;
        }
        if w32::IsWindow(hovered) == 0
            || w32::IsWindowVisible(hovered) == 0
            || w32::IsWindowEnabled(hovered) == 0
        {
            return;
        }
        if w32::GetWindowThreadProcessId(hovered, ptr::null_mut()) != w32::GetCurrentThreadId() {
            return;
        }
        let msg_root = w32::GetAncestor(msg.hwnd, w32::GA_ROOT);
        let hovered_root = w32::GetAncestor(hovered, w32::GA_ROOT);
        if !msg_root.is_null() && hovered_root == msg_root {
            msg.hwnd = hovered;
        }
    }
}

/// Pumps one pending Win32 message (with menu accelerator translation).
#[cfg(windows)]
pub(super) fn pump_one_message(msg: &mut win_sys::Msg) -> bool {
    let got = unsafe { win_sys::GetMessageW(msg, ptr::null_mut(), 0, 0) };
    if got <= 0 {
        return false;
    }
    redirect_mouse_wheel_to_hovered(msg);
    let translated = try_translate_form_accel(msg) || try_mdi_accel(msg);
    if !translated {
        unsafe {
            let _ = win_sys::TranslateMessage(msg);
            let _ = win_sys::DispatchMessageW(msg);
        }
    }
    true
}

/// Route the standard document shortcuts only inside a native MDI client.
#[cfg(windows)]
fn try_mdi_accel(msg: &mut win_sys::Msg) -> bool {
    // Ctrl+Tab, Ctrl+F4 and Ctrl+F6.
    if !matches!(msg.message, w32::WM_KEYDOWN | w32::WM_SYSKEYDOWN)
        || !matches!(msg.wparam, 0x09 | 0x73 | 0x75)
    {
        return false;
    }
    #[link(name = "user32")]
    extern "system" {
        fn TranslateMDISysAccel(hwnd: Handle, msg: *mut win_sys::Msg) -> i32;
    }
    let mut w = msg.hwnd;
    let mut name = [0u16; 16];
    unsafe {
        while !w.is_null() {
            let n = w32::GetClassNameW(w, name.as_mut_ptr(), name.len() as i32);
            if n == 9 && name[..9].iter().copied().eq("MDIClient".encode_utf16()) {
                return TranslateMDISysAccel(w, msg) != 0;
            }
            w = w32::GetParent(w);
        }
    }
    false
}

#[cfg(windows)]
pub(super) fn try_translate_form_accel(msg: &mut win_sys::Msg) -> bool {
    let active = unsafe { win_sys::GetActiveWindow() };
    if active.is_null() {
        return false;
    }
    let pair: Option<(Handle, usize)> = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.forms.forms.iter().find_map(|f| {
            if f.haccel == 0 {
                return None;
            }
            let h = f.main_hunit();
            if h == 0 {
                return None;
            }
            let w = ui_host::get_hwnd_of_cwnd_object(h);
            if !w.is_null() && (w == active || unsafe { w32::IsChild(w, active) != 0 }) {
                Some((w, f.haccel))
            } else {
                None
            }
        })
    };
    if let Some((w, haccel)) = pair {
        return unsafe { win_sys::TranslateAcceleratorW(w, haccel as *mut c_void, msg) != 0 };
    }
    false
}

#[cfg(windows)]
pub(super) fn run_idle_callbacks() {
    let cbs: Vec<(usize, extern "C" fn(*mut c_void), usize)> = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.idle_callbacks
            .iter()
            .map(|e| (e.hwnd, e.callback, e.arg))
            .collect()
    };
    for (hwnd_u, cb, arg) in cbs.into_iter().rev() {
        let hwnd = hwnd_u as Handle;
        if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
            unregister_idle_callback(hwnd);
            continue;
        }
        cb(arg as *mut c_void);
    }
}

pub fn do_events() {
    #[cfg(windows)]
    {
        let mut msg = win_sys::Msg::default();
        while unsafe { win_sys::PeekMessageW(&mut msg, ptr::null_mut(), 0, 0, win_sys::PM_NOREMOVE) != 0 } {
            if msg.message == win_sys::WM_QUIT {
                return;
            }
            if !pump_one_message(&mut msg) {
                return;
            }
        }
    }
}

pub fn message_loop(modal_mode: bool) {
    #[cfg(windows)]
    {
        let has_live = {
            let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
            g.forms.has_live_window()
        };
        if !modal_mode && !has_live {
            return;
        }
        let prev_active = MSG_LOOP_ACTIVE.swap(true, Ordering::AcqRel);
        let mut msg = win_sys::Msg::default();
        loop {
            if modal_mode && MODAL_FORM_ID.load(Ordering::Acquire) == 0 {
                break;
            }
            if !modal_mode {
                let live = {
                    let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
                    g.forms.has_live_window()
                };
                if !live {
                    break;
                }
            }
            if unsafe {
                win_sys::PeekMessageW(&mut msg, ptr::null_mut(), 0, 0, win_sys::PM_NOREMOVE) == 0
            } {
                run_idle_callbacks();
                if modal_mode && MODAL_FORM_ID.load(Ordering::Acquire) == 0 {
                    break;
                }
                unsafe {
                    let _ = win_sys::WaitMessage();
                }
                continue;
            }
            if modal_mode && msg.message == win_sys::WM_QUIT {
                break;
            }
            if !pump_one_message(&mut msg) {
                break;
            }
        }
        MSG_LOOP_ACTIVE.store(prev_active, Ordering::Release);
    }
    #[cfg(not(windows))]
    let _ = modal_mode;
}

pub fn register_idle_callback(
    hwnd: Handle,
    callback: Option<extern "C" fn(*mut c_void)>,
    arg: *mut c_void,
) {
    let Some(cb) = callback else {
        return;
    };
    #[cfg(windows)]
    if hwnd.is_null() || unsafe { w32::IsWindow(hwnd) == 0 } {
        return;
    }
    let key = hwnd as usize;
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    if g.idle_callbacks.iter().any(|e| e.hwnd == key) {
        return;
    }
    g.idle_callbacks.push(IdleEntry {
        hwnd: key,
        callback: cb,
        arg: arg as usize,
    });
}

pub fn unregister_idle_callback(hwnd: Handle) {
    let key = hwnd as usize;
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    g.idle_callbacks.retain(|e| e.hwnd != key);
}

/// Dispatches a `WM_COMMAND` menu selection (`cmd_id >= 20000`) from `types/window.rs`.
pub fn dispatch_menu_command(form_id: u32, cmd_id: u32) -> bool {
    let unit_id = {
        let g = app_state().lock().unwrap_or_else(|e| e.into_inner());
        g.forms.resolve_menu_command(form_id, cmd_id)
    };
    let Some(uid) = unit_id else {
        return false;
    };
    let mut evt = EventNotify::new(form_id, uid, 0);
    process_event1(&mut evt) != 0
}

/// Builds a fresh standalone Win32 popup `HMENU` for a form's menu unit (supports hidden
/// popup-only top-level menus, visible menus by exact `unit_id`, and nested submenus).
/// Caller owns the returned `HMENU` and must call `DestroyMenu` after `TrackPopupMenu`.
#[cfg(windows)]
pub fn build_popup_menu_for_unit(form_id: u32, unit_id: u32) -> *mut c_void {
    let mut g = app_state().lock().unwrap_or_else(|e| e.into_inner());
    if form_id != 0 {
        if let Some(form) = g.forms.find_form_mut(form_id) {
            return menu_runtime::build_popup_menu_for_unit(form, unit_id);
        }
    }
    if unit_id != 0 {
        for form in &mut g.forms.forms {
            let h = menu_runtime::build_popup_menu_for_unit(form, unit_id);
            if !h.is_null() {
                return h;
            }
        }
    }
    ptr::null_mut()
}
