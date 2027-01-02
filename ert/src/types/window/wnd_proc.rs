use core::ffi::{c_char, c_void};
use core::mem::{size_of, zeroed};
use core::ptr;

use edk::abi::Handle;

use crate::runtime::ui_common::{
    cstr_to_string, fire_unit_event_full, handle_container_reflect, w32, K_MSG_DESTROY_FORM,
    K_MSG_DIALOG_KEY, K_MSG_SET_TOPMOST, K_MSG_SET_TRAY_ICON, K_MSG_TRAY_CALLBACK,
};

use super::helpers::{
    apply_window_shape_for_hwnd, find_default_button_child, is_push_button_hwnd, skip_focus_child,
};
use super::state::{paint_winform_surface, WinFormState};

// WinForm Subclass Message Handler & WM_NCDESTROY Cleanup

pub(super) unsafe fn winform_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    // Container reflection for hosted child controls.
    if let Some(lr) = handle_container_reflect(hwnd, msg, wparam, lparam) {
        return Some(lr);
    }

    if state_raw.is_null() {
        return None;
    }

    match msg {
        w32::WM_ERASEBKGND => {
            let hdc = wparam as Handle;
            if !hdc.is_null() && w32::WindowFromDC(hdc) != hwnd {
                let mut dirty = w32::RECT::default();
                if w32::GetClipBox(hdc, &mut dirty) <= 0 || w32::IsRectEmpty(&dirty) != 0 {
                    w32::GetClientRect(hwnd, &mut dirty);
                }
                paint_winform_surface(state_raw, hwnd, hdc, dirty);
            }
            Some(1)
        }

        w32::WM_PAINT => {
            let mut ps: w32::PAINTSTRUCT = zeroed();
            let hdc = w32::BeginPaint(hwnd, &mut ps);
            if !hdc.is_null() {
                let mut dirty = ps.rc_paint;
                if w32::IsRectEmpty(&dirty) != 0 {
                    w32::GetClipBox(hdc, &mut dirty);
                }
                paint_winform_surface(state_raw, hwnd, hdc, dirty);
            }
            w32::EndPaint(hwnd, &ps);
            Some(0)
        }

        w32::WM_PRINTCLIENT => {
            let hdc = wparam as Handle;
            if !hdc.is_null() {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                paint_winform_surface(state_raw, hwnd, hdc, rc);
            }
            Some(0)
        }

        w32::WM_NCACTIVATE => {
            let (in_design, keep_active) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.props.keep_title_bar_active != 0)
            };
            if in_design || (wparam == 0 && keep_active) {
                let en = if w32::IsWindowEnabled(hwnd) != 0 { 1 } else { 0 };
                return Some(w32::DefSubclassProc(hwnd, w32::WM_NCACTIVATE, en, 0));
            }
            None
        }

        w32::WM_NCHITTEST => {
            let (in_design, free_move) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.props.free_move != 0)
            };
            if !in_design && free_move {
                let hit = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
                return Some(if hit == w32::HTCLIENT {
                    w32::HTCAPTION
                } else {
                    hit
                });
            }
            None
        }

        w32::WM_SIZE => {
            let (in_design, form_id, unit_id, shape) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id, st.props.shape)
            };
            if shape != 0 {
                apply_window_shape_for_hwnd(hwnd, shape);
            }
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 4, &[]); // 尺寸被改变
            }
            None
        }

        w32::WM_MOVE => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 3, &[]); // 位置被改变
            }
            None
        }

        w32::WM_SHOWWINDOW => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let ev = if wparam != 0 { 10 } else { 11 }; // 被显示 / 被隐藏
                let _ = fire_unit_event_full(form_id, unit_id, ev, &[]);
            }
            None
        }

        w32::WM_ACTIVATE => {
            let (in_design, form_id, unit_id, fire_first) = {
                let st = &mut *(state_raw as *mut WinFormState);
                let state = (wparam & 0xFFFF) as u16;
                if !st.in_design_mode && state != w32::WA_INACTIVE && !st.has_activated {
                    st.has_activated = true;
                    (false, st.form_id, st.unit_id, true)
                } else {
                    (st.in_design_mode, st.form_id, st.unit_id, false)
                }
            };
            if !in_design {
                let state = (wparam & 0xFFFF) as u16;
                if state != w32::WA_INACTIVE {
                    if fire_first {
                        let _ = fire_unit_event_full(form_id, unit_id, 8, &[]); // 首次激活
                    }
                    if w32::IsWindow(hwnd) != 0 {
                        let _ = fire_unit_event_full(form_id, unit_id, 5, &[]); // 被激活
                    }
                } else {
                    let _ = fire_unit_event_full(form_id, unit_id, 6, &[]); // 被取消激活
                }
            }
            None
        }

        w32::WM_COMMAND => {
            if lparam == 0 {
                let (in_design, form_id) = {
                    let st = &*(state_raw as *const WinFormState);
                    (st.in_design_mode, st.form_id)
                };
                let cmd_id = (wparam & 0xFFFF) as u32;
                if !in_design
                    && cmd_id >= crate::runtime::menu_runtime::MENU_CMD_BASE
                    && crate::runtime::core_app::dispatch_menu_command(form_id, cmd_id)
                {
                    return Some(0);
                }
            }
            None
        }

        w32::WM_CLOSE => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let mut allow = true;
                for ev_idx in [12i32, 1i32] {
                    // 窗口可否被关闭, 可否被关闭
                    let (handled, has_ret, ret) =
                        fire_unit_event_full(form_id, unit_id, ev_idx, &[]);
                    if handled && has_ret && ret == 0 {
                        allow = false;
                        break;
                    }
                }
                if allow && w32::IsWindow(hwnd) != 0 {
                    w32::DestroyWindow(hwnd);
                }
                return Some(0);
            }
            None
        }

        w32::WM_QUERYENDSESSION => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let (handled, has_ret, ret) = fire_unit_event_full(form_id, unit_id, 1, &[]);
                let ok = w32::IsWindow(hwnd) == 0 || !handled || !has_ret || ret != 0;
                return Some(if ok { 1 } else { 0 });
            }
            None
        }

        w32::WM_DESTROY => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 2, &[]); // 将被销毁
            }
            if w32::IsWindow(hwnd) != 0 {
                let st = &mut *(state_raw as *mut WinFormState);
                st.set_tray_icon(ptr::null_mut(), "");
            }
            None
        }

        K_MSG_TRAY_CALLBACK => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const WinFormState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let action = match lparam as u32 {
                    w32::WM_LBUTTONUP => 1,                        // #单击左键
                    w32::WM_LBUTTONDBLCLK => 2,                    // #双击
                    w32::WM_RBUTTONUP | w32::WM_CONTEXTMENU => 3, // #单击右键
                    _ => 0,
                };
                if action != 0 {
                    let _ = fire_unit_event_full(form_id, unit_id, 9, &[action]); // 托盘事件
                }
            }
            Some(0)
        }

        K_MSG_DESTROY_FORM => {
            if w32::IsWindow(hwnd) != 0 {
                w32::DestroyWindow(hwnd);
            }
            Some(0)
        }

        K_MSG_DIALOG_KEY => {
            let (in_design, esc_close, enter_move_focus) = {
                let st = &*(state_raw as *const WinFormState);
                (
                    st.in_design_mode,
                    st.props.esc_close != 0,
                    st.props.enter_move_focus != 0,
                )
            };
            if in_design {
                return Some(0);
            }
            let vk = wparam & 0xFFFF;
            let shift = (wparam & 0x1_0000) != 0;
            let mut src = lparam as Handle;
            if src.is_null() || w32::IsWindow(src) == 0 {
                src = hwnd;
            }
            if vk == w32::VK_ESCAPE {
                if esc_close {
                    w32::SendMessageW(hwnd, w32::WM_CLOSE, 0, 0);
                    return Some(1);
                }
                return Some(0);
            }
            if vk == w32::VK_RETURN {
                if src != hwnd && is_push_button_hwnd(src) {
                    w32::SendMessageW(src, w32::BM_CLICK, 0, 0);
                    return Some(1);
                }
                if enter_move_focus && skip_focus_child(hwnd, src, true) {
                    return Some(1);
                }
                let def_btn = find_default_button_child(hwnd);
                if !def_btn.is_null() {
                    w32::SendMessageW(def_btn, w32::BM_CLICK, 0, 0);
                    return Some(1);
                }
                return Some(0);
            }
            if vk == w32::VK_TAB {
                return Some(if skip_focus_child(hwnd, src, !shift) {
                    1
                } else {
                    0
                });
            }
            Some(0)
        }

        K_MSG_SET_TRAY_ICON => {
            let icon = wparam as Handle;
            let tip_ptr = lparam as *const c_char;
            let tip = cstr_to_string(tip_ptr);
            let st = &mut *(state_raw as *mut WinFormState);
            st.set_tray_icon(icon, &tip);
            Some(1)
        }

        K_MSG_SET_TOPMOST => {
            let st = &mut *(state_raw as *mut WinFormState);
            st.props.topmost = if wparam != 0 { 1 } else { 0 };
            Some(1)
        }

        // Designer private init/refresh notifications (ide/SupportLibrary.cpp)
        0x806F | 0x8076 => Some(0),

        _ => None,
    }
}

pub(super) unsafe fn winform_on_nc_destroy(state_raw: *mut c_void, hwnd: Handle) {
    if state_raw.is_null() {
        return;
    }
    let st = &mut *(state_raw as *mut WinFormState);
    if st.has_tray_icon {
        let nid = w32::NOTIFYICONDATAW {
            cbSize: size_of::<w32::NOTIFYICONDATAW>() as u32,
            hWnd: hwnd,
            uID: 100,
            ..Default::default()
        };
        let _ = w32::shell_notify_icon(w32::NIM_DELETE, &nid);
        st.has_tray_icon = false;
    }
    st.hwnd = ptr::null_mut();
    // Note: `ui_host::core_common_subclass_proc` automatically fires
    // `notify_unit_destroyed(form_id, 0)` for `kind_tag::WIN_FORM`.
}
