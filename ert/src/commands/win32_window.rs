use crate::types::type_ids::{DTP_MENU, OWNER_WINDOW};
use crate::runtime::{ui_common, ui_host, value};
use edk::abi::*;
#[cfg(windows)]
use core::ffi::c_char;
#[cfg(windows)]
use crate::runtime::{image, ui_common::w32};

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_GET_H_WND, entry_name: class_window_fn_get_h_wnd, name: "取窗口句柄", eg: "GetHWnd",
    explain: "取出本窗口或窗口组件的窗口句柄（即HWND）",
    owner_type: OWNER_WINDOW, ret: SDT_INT_PTR, level: CommandLevel::HIGH, symbol: "krnln_fnGetHWnd",
    body: |ret, args| {
    let hwnd = ui_host::resolve_arg_hwnd(args, 0, true);
        value::write_intptr(ret, hwnd as isize);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_DESTROY, entry_name: class_window_fn_destroy, name: "销毁", eg: "destroy",
    explain: "销毁本窗口或窗口组件。窗口被销毁后，所有在载入本窗口之后对本窗口及其内窗口组件所进行的修改或设置都将被抛弃，窗口被销毁后如想再次使用必须重新装载。注意：当窗口调用本方法进行销毁时，窗口并不会被立即销毁，而会被推迟到其它所有现存窗口事件处理完毕后才会被真正销毁",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnDestroy",
    args: [
        edk::edk_arg!(
            "立即销毁",
            SDT_BOOL,
            ArgState::OPTIONAL,
            "通常情况下，调用销毁方法后为了考虑到事件处理子程序的后续安全操作，窗口真正的销毁工作会被延迟到所处事件处理子程序执行完毕后再进行，但有时由于某种特殊需要，可能希望窗口能够立即被销毁，设置本参数为真即可。注：1.核心库4.6版本以前(不包括4.6)由于不支持本参数，执行本方法始终会立即销毁；2.本参数仅在销毁窗口时有效，销毁窗口组件时始终都采取立即销毁方式。如果被省略，则参数默认值为假"
        ),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if h.is_null() {
                return;
            }
            let immediate = value::arg_at(args, 1)
                .map(|s| s.dt_data_type != SDT_NULL && unsafe { s.value.bool_val != 0 })
                .unwrap_or(false);
            let hunit = ui_host::find_hunit_by_hwnd(h);
            let is_native_win_form =
                hunit != 0 && ui_host::find_kind_tag(hunit) == ui_common::kind_tag::WIN_FORM;
            if is_native_win_form && !immediate {
                unsafe {
                    w32::PostMessageW(h, ui_common::K_MSG_DESTROY_FORM, 0, 0);
                }
            } else {
                unsafe {
                    w32::DestroyWindow(h);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_common::K_MSG_DESTROY_FORM, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_SET_FOCUS, entry_name: class_window_fn_set_focus, name: "获取焦点", eg: "SetFocus",
    explain: "将焦点移动到窗口组件。如果对窗口使用本方法，窗口将自动把焦点转移到第一个有能力保留焦点的窗口组件上去",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnSetFocus",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::SetFocus(h);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_IS_HAVE_FOCUS, entry_name: class_window_fn_is_have_focus, name: "可有焦点", eg: "IsFocus",
    explain: "如果当前窗口组件具有焦点，则返回真，否则返回假",
    owner_type: OWNER_WINDOW, ret: SDT_BOOL, symbol: "krnln_fnIsHaveFocus",
    body: |ret, args| {
    let mut focused = false;
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    let hf = w32::GetFocus();
                    if !hf.is_null() && (hf == h || w32::GetParent(hf) == h) {
                        focused = true;
                    }
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
        value::write_bool(ret, focused);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_GET_CLIENT_WIDTH, entry_name: class_window_fn_get_client_width, name: "取用户区宽度",
    eg: "GetClientWidth",
    explain: "返回窗口或窗口组件用户区域的宽度，单位为像素点。对窗口而言，用户区域为窗口区域减去标题栏、菜单栏、边框后的区域；对窗口组件而言，用户区域等同于其窗口组件区域",
    owner_type: OWNER_WINDOW, ret: SDT_INT, symbol: "krnln_fnGetClientWidth",
    body: |ret, args| {
    let mut width = 0i32;
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                let mut rc = w32::RECT::default();
                if unsafe { w32::GetClientRect(h, &mut rc) } != 0 {
                    width = rc.right - rc.left;
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
        value::write_int(ret, width);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_GET_CLIENT_HEIGHT, entry_name: class_window_fn_get_client_height, name: "取用户区高度",
    eg: "GetClientHeight",
    explain: "返回窗口或窗口组件用户区域的高度，单位为像素点。对窗口而言，用户区域为窗口区域减去标题栏、菜单栏、边框后的区域；对窗口组件而言，用户区域等同于其窗口组件区域",
    owner_type: OWNER_WINDOW, ret: SDT_INT, symbol: "krnln_fnGetClientHeight",
    body: |ret, args| {
    let mut height = 0i32;
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                let mut rc = w32::RECT::default();
                if unsafe { w32::GetClientRect(h, &mut rc) } != 0 {
                    height = rc.bottom - rc.top;
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
        value::write_int(ret, height);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_LOCK_WINDOW_UPDATE, entry_name: class_window_fn_lock_window_update, name: "禁止重画",
    eg: "LockWindowUpdate",
    explain: "禁止窗口或窗口组件重画，以避免当频繁进行操作时引起闪烁。注意调用本命令后必须调用“允许重画”命令进行恢复",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnLockWindowUpdate",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::LockWindowUpdate(h);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_UNLOCK_WINDOW_UPDATE, entry_name: class_window_fn_unlock_window_update, name: "允许重画",
    eg: "UnlockWindowUpdate",
    explain: "重新允许被禁止的窗口或窗口组件重画",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnUnlockWindowUpdate",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let _ = ui_host::resolve_arg_hwnd(args, 0, true);
            unsafe {
                w32::LockWindowUpdate(core::ptr::null_mut());
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_INVALIDATE, entry_name: class_window_fn_invalidate, name: "重画", eg: "invalidate",
    explain: "通知 Windows 系统本窗口或窗口组件上的显示内容需要在以后被全部重画",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnInvalidate",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::InvalidateRect(h, core::ptr::null(), 1);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_INVALIDATE_RECT, entry_name: class_window_fn_invalidate_rect, name: "部分重画",
    eg: "InvalidateRect",
    explain: "通知 Windows 系统本窗口或窗口组件上的显示内容需要在以后被部分重画",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnInvalidateRect",
    args: [
        edk::edk_arg!("欲重画区域的左边", SDT_INT, ArgState::NONE, "单位为像素点，相对于用户区域的左边"),
        edk::edk_arg!("欲重画区域的顶边", SDT_INT, ArgState::NONE, "单位为像素点，相对于用户区域的顶边"),
        edk::edk_arg!("欲重画区域的宽度", SDT_INT, ArgState::NONE, "单位为像素点"),
        edk::edk_arg!("欲重画区域的高度", SDT_INT, ArgState::NONE, "单位为像素点"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            if args.len() < 5 {
                return;
            }
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if h.is_null() {
                return;
            }
            let left = value::read_i32(&args[1]);
            let top = value::read_i32(&args[2]);
            let width = value::read_i32(&args[3]);
            let height = value::read_i32(&args[4]);
            let rc = w32::RECT {
                left,
                top,
                right: left.saturating_add(width),
                bottom: top.saturating_add(height),
            };
            unsafe {
                w32::InvalidateRect(h, &rc, 1);
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_VALIDATE, entry_name: class_window_fn_validate, name: "取消重画", eg: "validate",
    explain: "通知 Windows 系统本窗口或窗口组件不再需要被重画，保留现有的全部显示内容",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnValidate",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::ValidateRect(h, core::ptr::null());
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_UPDATE_WINDOW, entry_name: class_window_fn_update_window, name: "刷新显示",
    eg: "UpdateWindow",
    explain: "如果本窗口或窗口组件上的显示内容需要被全部或部分重画，则立即进行重画更新，否则不进行任何操作直接返回",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnUpdateWindow",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::UpdateWindow(h);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_MOVE, entry_name: class_window_fn_move, name: "移动", eg: "move",
    explain: "改变窗口或窗口组件的位置或尺寸",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnMove",
    args: [
        edk::edk_arg!("左边", SDT_INT, ArgState::OPTIONAL, "单位为像素点。如被省略则不改变左边原位置"),
        edk::edk_arg!("顶边", SDT_INT, ArgState::OPTIONAL, "单位为像素点。如被省略则不改变顶边原位置"),
        edk::edk_arg!("宽度", SDT_INT, ArgState::OPTIONAL, "单位为像素点。如被省略或等于 -1 ，则不改变原宽度"),
        edk::edk_arg!("高度", SDT_INT, ArgState::OPTIONAL, "单位为像素点。如被省略或等于 -1 ，则不改变原高度"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if h.is_null() {
                return;
            }
            let mut rc = w32::RECT::default();
            if unsafe { w32::GetWindowRect(h, &mut rc) } == 0 {
                return;
            }
            let style = unsafe { ui_common::get_window_style(h) };
            if (style & w32::WS_CHILD) != 0 {
                let h_parent = unsafe { w32::GetParent(h) };
                if !h_parent.is_null() {
                    unsafe {
                        w32::MapWindowPoints(
                            core::ptr::null_mut(),
                            h_parent,
                            (&mut rc as *mut w32::RECT) as *mut w32::POINT,
                            2,
                        );
                    }
                }
            }
            let orig = rc;
            if let Some(slot) = value::arg_at(args, 1) {
                if slot.dt_data_type != SDT_NULL {
                    let left = value::read_i32(&slot);
                    let dx = left - rc.left;
                    rc.left = left;
                    rc.right += dx;
                }
            }
            if let Some(slot) = value::arg_at(args, 2) {
                if slot.dt_data_type != SDT_NULL {
                    let top = value::read_i32(&slot);
                    let dy = top - rc.top;
                    rc.top = top;
                    rc.bottom += dy;
                }
            }
            if let Some(slot) = value::arg_at(args, 3) {
                if slot.dt_data_type != SDT_NULL {
                    let w = value::read_i32(&slot);
                    if w != -1 {
                        rc.right = rc.left + w;
                    }
                }
            }
            if let Some(slot) = value::arg_at(args, 4) {
                if slot.dt_data_type != SDT_NULL {
                    let h_new = value::read_i32(&slot);
                    if h_new != -1 {
                        rc.bottom = rc.top + h_new;
                    }
                }
            }
            if unsafe { w32::EqualRect(&orig, &rc) } == 0 {
                unsafe {
                    w32::MoveWindow(h, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, 1);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_Z_ORDER, entry_name: class_window_fn_z_order, name: "调整层次", eg: "ZOrder",
    explain: "改变窗口或窗口组件的现行所处层次",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnZOrder",
    args: [
        edk::edk_arg!(
            "欲调整到的层次",
            SDT_INT,
            ArgState::OPTIONAL,
            "可以为以下常量之一： 1、#顶层； 2、#底层； 3、#最高层； 4、#次高层。如果被省略，默认为“#顶层”"
        ),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if h.is_null() {
                return;
            }
            let mode = value::arg_at(args, 1)
                .filter(|s| s.dt_data_type != SDT_NULL)
                .map(|s| value::read_i32(&s))
                .unwrap_or(1);
            let insert_after = match mode {
                m if m <= 1 => w32::HWND_TOP,
                2 => w32::HWND_BOTTOM,
                3 => w32::HWND_TOPMOST,
                _ => w32::HWND_NOTOPMOST,
            };
            let hunit = ui_host::find_hunit_by_hwnd(h);
            if hunit != 0 && ui_host::find_kind_tag(hunit) == ui_common::kind_tag::WIN_FORM {
                unsafe {
                    w32::SendMessageW(
                        h,
                        ui_common::K_MSG_SET_TOPMOST,
                        usize::from(insert_after == w32::HWND_TOPMOST),
                        0,
                    );
                }
            }
            unsafe {
                w32::SetWindowPos(
                    h,
                    insert_after,
                    0,
                    0,
                    0,
                    0,
                    w32::SWP_NOMOVE | w32::SWP_NOSIZE | w32::SWP_NOACTIVATE,
                );
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_common::K_MSG_SET_TOPMOST, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_POPUP_MENU, entry_name: class_window_fn_popup_menu, name: "弹出菜单", eg: "PopupMenu",
    explain: "用于在窗口上的当前鼠标位置或指定坐标位置显示弹出式菜单，如果调用对象为窗口组件，则自动使用其所在的窗口",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnPopupMenu",
    args: [
        edk::edk_arg!("欲弹出的菜单", DTP_MENU, ArgState::NONE, "指定菜单内必须包含有子菜单，且所处窗口必须与调用对象窗口一致"),
        edk::edk_arg!("水平显示位置", SDT_INT, ArgState::OPTIONAL, "单位为像素点，相对于屏幕左边。如果被省略，将自动使用当前鼠标位置"),
        edk::edk_arg!("垂直显示位置", SDT_INT, ArgState::OPTIONAL, "单位为像素点，相对于屏幕顶边。如果被省略，将自动使用当前鼠标位置"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            run_popup_menu(args, false);
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_common::CLR_DEFAULT, ui_host::resolve_arg_hwnd);
        }
    },
}

/// Resolves the root window `HWND` for form-level window methods (`PopupMenu`,
/// `PopupTrayMenu`, `SetShapePic`, `SetTrayIcon`), supporting native `窗口`,
/// child controls, foreign `1007` `HWND`s, and raw numeric `HWND`s.
#[cfg(windows)]
pub(crate) fn resolve_form_hwnd_any(args: &[MDataInf]) -> Handle {
    let Some(slot) = value::arg_at(args, 0) else {
        return core::ptr::null_mut();
    };
    let h = if ui_common::is_numeric_handle_type(slot.dt_data_type) {
        ui_host::resolve_arg_hwnd(args, 0, true)
    } else {
        let fh = ui_host::resolve_form_hwnd(args);
        if !fh.is_null() {
            fh
        } else {
            ui_host::resolve_arg_hwnd(args, 0, true)
        }
    };
    if h.is_null() {
        return h;
    }
    let style = unsafe { ui_common::get_window_style(h) };
    if (style & w32::WS_CHILD) != 0 {
        let root = unsafe { w32::GetAncestor(h, w32::GA_ROOT) };
        if !root.is_null() && unsafe { w32::IsWindow(root) } != 0 {
            return root;
        }
    }
    h
}

#[cfg(windows)]
pub(crate) fn run_popup_menu(args: &[MDataInf], is_tray: bool) {
    if args.len() < 2 {
        return;
    }
    let h_form = resolve_form_hwnd_any(args);
    if h_form.is_null() {
        return;
    }

    let Some(menu_slot) = value::arg_at(args, 1) else {
        return;
    };
    let mut h_popup: w32::HMENU = core::ptr::null_mut();
    let mut owned_popup = false;
    if ui_common::is_numeric_handle_type(menu_slot.dt_data_type) {
        let cand = ui_common::read_msg_param(args, 1) as w32::HMENU;
        if !cand.is_null() && unsafe { w32::IsMenu(cand) } != 0 {
            h_popup = cand;
        }
    } else {
        let (mut m_form, m_unit) = unsafe { (menu_slot.value.unit.form_id, menu_slot.value.unit.unit_id) };
        if m_form == 0 {
            if let Some(recv) = value::arg_at(args, 0) {
                if !ui_common::is_numeric_handle_type(recv.dt_data_type) {
                    m_form = unsafe { recv.value.unit.form_id };
                }
            }
        }
        let built = crate::runtime::core_app::build_popup_menu_for_unit(m_form, m_unit);
        if !built.is_null() {
            h_popup = built;
            owned_popup = true;
        }
    }
    if h_popup.is_null() {
        let h_bar = unsafe { w32::GetMenu(h_form) };
        if !h_bar.is_null() && unsafe { w32::IsMenu(h_bar) } != 0 {
            let cnt = unsafe { w32::GetMenuItemCount(h_bar) };
            if cnt > 0 {
                let uid = unsafe { menu_slot.value.unit.unit_id };
                let idx = if (uid as usize) < (cnt as usize) {
                    uid as i32
                } else {
                    0
                };
                h_popup = unsafe { w32::GetSubMenu(h_bar, idx) };
            }
        }
    }
    if h_popup.is_null() || unsafe { w32::IsMenu(h_popup) } == 0 {
        return;
    }

    let mut pt = w32::POINT::default();
    unsafe {
        w32::GetCursorPos(&mut pt);
    }
    if !is_tray {
        pt.x += 3;
        pt.y += 3;
        if let Some(sx) = value::arg_at(args, 2) {
            if sx.dt_data_type != SDT_NULL {
                pt.x = value::read_i32(&sx);
            }
        }
        if let Some(sy) = value::arg_at(args, 3) {
            if sy.dt_data_type != SDT_NULL {
                pt.y = value::read_i32(&sy);
            }
        }
        unsafe {
            w32::SetForegroundWindow(h_form);
            w32::TrackPopupMenu(
                h_popup,
                w32::TPM_RIGHTBUTTON,
                pt.x,
                pt.y,
                0,
                h_form,
                core::ptr::null(),
            );
            w32::PostMessageW(h_form, w32::WM_NULL, 0, 0);
        }
    } else {
        unsafe {
            w32::SetForegroundWindow(h_form);
            w32::TrackPopupMenu(
                h_popup,
                w32::TPM_RIGHTALIGN,
                pt.x - 5,
                pt.y - 5,
                0,
                h_form,
                core::ptr::null(),
            );
            w32::PostMessageW(h_form, w32::WM_NULL, 0, 0);
        }
    }
    if owned_popup {
        unsafe {
            w32::DestroyMenu(h_popup);
        }
    }
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_SEND_MESSAGE, entry_name: class_window_fn_send_message, name: "发送信息",
    eg: "SendMessage",
    explain: "将指定信息发送到窗口或窗口组件，并等待且取回信息反馈值",
    owner_type: OWNER_WINDOW, ret: SDT_INT_PTR, level: CommandLevel::SECONDARY, symbol: "krnln_fnSendMessage",
    args: [
        edk::edk_arg!("信息值", SDT_INT),
        edk::edk_arg!("参数1", SDT_INT_PTR, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("参数2", SDT_INT_PTR, ArgState::HAS_DEFAULT_VALUE),
    ],
    body: |ret, args| {
    let mut result_val: isize = 0;
        #[cfg(windows)]
        {
            if args.len() >= 2 {
                let h = ui_host::resolve_arg_hwnd(args, 0, true);
                if !h.is_null() {
                    let msg = value::arg_at(args, 1)
                        .map(|s| value::read_i32(&s) as u32)
                        .unwrap_or(0);
                    let wp = ui_common::read_msg_param(args, 2);
                    let lp = ui_common::read_msg_param(args, 3) as isize;
                    result_val = unsafe { w32::SendMessageW(h, msg, wp, lp) };
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_common::read_msg_param, ui_host::resolve_arg_hwnd, value::arg_at);
        }
        value::write_intptr(ret, result_val);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_POST_MESSAGE, entry_name: class_window_fn_post_message, name: "投递信息",
    eg: "PostMessage",
    explain: "将指定信息发送到窗口或窗口组件，不等待直接返回",
    owner_type: OWNER_WINDOW, level: CommandLevel::SECONDARY, symbol: "krnln_fnPostMessage",
    args: [
        edk::edk_arg!("信息值", SDT_INT),
        edk::edk_arg!("参数1", SDT_INT_PTR, ArgState::HAS_DEFAULT_VALUE),
        edk::edk_arg!("参数2", SDT_INT_PTR, ArgState::HAS_DEFAULT_VALUE),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            if args.len() < 2 {
                return;
            }
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if h.is_null() {
                return;
            }
            let msg = value::arg_at(args, 1)
                .map(|s| value::read_i32(&s) as u32)
                .unwrap_or(0);
            let wp = ui_common::read_msg_param(args, 2);
            let lp = ui_common::read_msg_param(args, 3) as isize;
            unsafe {
                w32::PostMessageW(h, msg, wp, lp);
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_common::read_msg_param, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_GET_SPEC_TAG_UNIT, entry_name: class_window_fn_get_spec_tag_unit, name: "取标记组件",
    eg: "GetSpecTagUnit",
    explain: "返回当前窗口中具有指定标记数值文本的组件。如果不存在，将产生运行时错误",
    owner_type: OWNER_WINDOW, ret: SDT_ALL, symbol: "krnln_fnGetSpecTagUnit",
    args: [edk::edk_arg!("欲寻找组件的标记数值", SDT_INT, ArgState::NONE, "即该组件的“标记”属性文本的数值形式")],
    body: |ret, args| {
    value::write_null(ret);
        if args.len() < 2 {
            return;
        }
        let form_id = unsafe { args[0].value.unit.form_id };
        let tag = value::read_i32(&args[1]);
        if let Some((unit_id, dt_data_type)) = crate::runtime::core_app::tagged_child(form_id, tag) {
            if !ret.is_null() {
                let mut value = MDataValue::zeroed();
                value.unit = UnitRef { form_id, unit_id };
                unsafe { ret.write_unaligned(MDataInf { value, dt_data_type }) };
            }
            return;
        }
        edk::host::report_error("未找到指定标记的组件");
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_SET_SHAPE_PIC, entry_name: class_window_fn_set_shape_pic, name: "置外形图片",
    eg: "SetShapePic",
    explain: "使用图片来设置窗口的外形，注意图片类型不能为图标及鼠标指针。另外，图片的轮廓应该尽量简单，以免影响窗口的刷新速度。如果调用对象为窗口组件，将自动使用其所在的窗口。成功返回真，失败返回假",
    owner_type: OWNER_WINDOW, ret: SDT_BOOL, symbol: "krnln_fnSetShapePic",
    args: [
        edk::edk_arg!("图片数据", SDT_ALL, ArgState::NONE, "参数值可以为 .JPG、.GIF、.BMP、.DIB 等等被支持格式的图片数据、图片资源或图片文件名"),
        edk::edk_arg!("透明颜色", SDT_INT, ArgState::OPTIONAL, "指定图片中透明部分的颜色。如果被省略，默认为白色"),
    ],
    body: |ret, args| {
    let mut ok = false;
        #[cfg(windows)]
        {
            let h_form = resolve_form_hwnd_any(args);
            if !h_form.is_null() {
                if let Some(bytes) = ui_common::load_blob_from_arg(args, 1) {
                    if !bytes.is_empty() {
                        let clr_trans = match value::arg_at(args, 2) {
                            Some(slot) if slot.dt_data_type != SDT_NULL => {
                                let raw = value::read_i32(&slot) as u32;
                                if raw == ui_common::CLR_DEFAULT || raw == ui_common::CLR_INVALID {
                                    raw
                                } else {
                                    raw & 0x00FF_FFFF
                                }
                            }
                            _ => 0x00FF_FFFF, // Default white RGB(255, 255, 255)
                        };
                        if let Some(img) = image::decode(&bytes, 0) {
                            let hrgn = ui_common::create_region_from_image(&img, clr_trans);
                            if !hrgn.is_null() {
                                if unsafe { w32::SetWindowRgn(h_form, hrgn, 1) } != 0 {
                                    ok = true;
                                } else {
                                    unsafe {
                                        w32::DeleteObject(hrgn);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
        value::write_bool(ret, ok);
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_ACTIVATE_WND, entry_name: class_window_fn_activate_wnd, name: "激活", eg: "Activate",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnActivateWnd",
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h = ui_host::resolve_arg_hwnd(args, 0, true);
            if !h.is_null() {
                unsafe {
                    w32::SetActiveWindow(h);
                    w32::SetForegroundWindow(h);
                }
            }
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_SET_TRAY_ICON, entry_name: class_window_fn_set_tray_icon, name: "置托盘图标",
    eg: "SetTrayIcon",
    explain: "设置本程序在系统托盘中的图标",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnSetTrayIcon",
    args: [
        edk::edk_arg!("图标数据", SDT_ALL, ArgState::OPTIONAL, "参数值可以为图标字节集数据、图标资源或图标文件名。如果省略本参数，默认为清除已有的本程序图标"),
        edk::edk_arg!("提示信息", SDT_TEXT, ArgState::OPTIONAL, "本参数指定当鼠标移动到图标上后显示的提示信息。如果省略本参数，默认为空文本"),
    ],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            let h_form = resolve_form_hwnd_any(args);
            if h_form.is_null() {
                return;
            }
            let mut h_icon: Handle = core::ptr::null_mut();
            if let Some(bytes) = ui_common::load_blob_from_arg(args, 1) {
                if !bytes.is_empty() {
                    let cx = unsafe { w32::GetSystemMetrics(w32::SM_CXSMICON) };
                    h_icon = ui_common::create_hicon_from_bytes(&bytes, cx);
                }
            }
            let tip_ptr: *const c_char = match value::arg_at(args, 2) {
                Some(slot) if slot.dt_data_type == SDT_TEXT => unsafe { slot.value.text_ptr },
                _ => core::ptr::null(),
            };
            let handled = unsafe {
                w32::SendMessageW(
                    h_form,
                    ui_common::K_MSG_SET_TRAY_ICON,
                    h_icon as usize,
                    tip_ptr as isize,
                )
            };
            if handled == 0 && !h_icon.is_null() {
                unsafe {
                    w32::DestroyIcon(h_icon);
                }
            }
        }
        #[cfg(not(windows))]
        {
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_POPUP_TRAY_MENU, entry_name: class_window_fn_popup_tray_menu, name: "弹出托盘菜单",
    eg: "PopupTrayMenu",
    explain: "在当前鼠标位置弹出指定菜单，本命令一般用作支持托盘菜单的弹出",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnPopupTrayMenu",
    args: [edk::edk_arg!("欲弹出的菜单", DTP_MENU, ArgState::NONE, "指定菜单内必须包含有子菜单，且所处窗口必须与调用对象窗口一致")],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            run_popup_menu(args, true);
        }
        #[cfg(not(windows))]
        {
        }
    },
}

edk::edk_raw_cmd! {
    const_name: CLASS_WINDOW_FN_SET_PARENT_WND, entry_name: class_window_fn_set_parent_wnd, name: "置父窗口",
    eg: "SetParentWnd",
    explain: "设置指定窗口或窗口组件为本对象窗口或窗口组件的父窗口",
    owner_type: OWNER_WINDOW, symbol: "krnln_fnSetParentWnd",
    args: [edk::edk_arg!("父窗口或窗口组件", SDT_ALL, ArgState::NONE, "参数值提供欲设置为本对象窗口组件父窗口的窗口或窗口组件")],
    body: |ret, args| {
    value::write_null(ret);
        #[cfg(windows)]
        {
            if args.len() < 2 {
                return;
            }
            let h_child = ui_host::resolve_arg_hwnd(args, 0, true);
            let h_parent = ui_host::resolve_arg_hwnd(args, 1, false);
            if h_child.is_null() || h_parent.is_null() || h_child == h_parent {
                return;
            }
            unsafe {
                w32::SetParent(h_child, h_parent);
            }
            ui_host::check_parent_change_for_hwnd(h_child);
        }
        #[cfg(not(windows))]
        {
            let _ = (args, ui_host::resolve_arg_hwnd);
        }
    },
}
