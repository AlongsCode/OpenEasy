use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{
    self, create_window_utf8, fire_unit_event_full, mark_reflected_handled, reflect_msg, w32,
    PropReader, PropWriter, ScopedHBrush, CLR_DEFAULT,
};
use crate::runtime::ui_host;

use super::cp_w32;
use super::popup::ColorPopupWindow;
use super::COLOR_PICKER_KIND_TAG;

// Exact `CPIColorPicker` v1 Binary Wire Layout

#[derive(Clone, Debug, Default, PartialEq, Eq)]
struct ColorPickerProps {
    color: u32,
    allow_transparent: i32,
}

impl ColorPickerProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(c) = rd.read_u32() {
            self.color = c;
        }
        if let Some(a) = rd.read_i32() {
            self.allow_transparent = a;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_u32(self.color);
        wr.write_i32(self.allow_transparent);
    }
}

// `ColorPickerState`, Owner-Draw Painting & Subclass Handler

struct ColorPickerState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: ColorPickerProps,
    display_color: u32,
    popup_active: bool,
}

impl ColorPickerState {
    unsafe fn set_display_color(&mut self, clr: u32) {
        self.display_color = clr;
        if !self.hwnd.is_null() && w32::IsWindow(self.hwnd) != 0 {
            w32::RedrawWindow(
                self.hwnd,
                ptr::null(),
                ptr::null_mut(),
                w32::RDW_INVALIDATE | w32::RDW_ERASE | w32::RDW_UPDATENOW,
            );
        }
    }

    unsafe fn paint_button(&self, hdc: Handle, item_rect: w32::RECT, state: u32) {
        if hdc.is_null() {
            return;
        }
        let mut bounds = item_rect;
        let disabled = (state & cp_w32::ODS_DISABLED) != 0;
        let pressed = (state & cp_w32::ODS_SELECTED) != 0 || self.popup_active;
        let edge_x = w32::GetSystemMetrics(cp_w32::SM_CXEDGE);
        let edge_y = w32::GetSystemMetrics(cp_w32::SM_CYEDGE);
        let arrow_w = w32::GetSystemMetrics(cp_w32::SM_CYHSCROLL)
            .max(5 * edge_x)
            .max(w32::GetSystemMetrics(cp_w32::SM_CXVSCROLL).max(5 * edge_y));

        w32::FillRect(hdc, &bounds, w32::GetStockObject(cp_w32::WHITE_BRUSH));

        let mut arrow = w32::RECT {
            left: bounds.right - edge_x - arrow_w,
            top: bounds.top + edge_y,
            right: bounds.right - edge_x,
            bottom: bounds.bottom - edge_y,
        };
        let mut dfc_flags = cp_w32::DFCS_SCROLLDOWN;
        if pressed {
            dfc_flags |= cp_w32::DFCS_PUSHED;
        }
        if disabled {
            dfc_flags |= cp_w32::DFCS_INACTIVE;
        }
        cp_w32::DrawFrameControl(hdc, &mut arrow, cp_w32::DFC_SCROLL, dfc_flags);
        w32::DrawEdge(hdc, &mut bounds, w32::EDGE_SUNKEN, w32::BF_RECT);

        cp_w32::InflateRect(&mut bounds, -(edge_x + 2), -(edge_y + 1));
        bounds.right -= arrow_w;
        if bounds.right > bounds.left && bounds.bottom > bounds.top {
            let fill = if disabled {
                w32::GetSysColor(w32::COLOR_BTNFACE)
            } else if self.display_color == CLR_DEFAULT {
                0x00FF_FFFF
            } else {
                self.display_color & 0x00FF_FFFF
            };
            let brush = ScopedHBrush::new(w32::CreateSolidBrush(fill));
            let old_b = w32::SelectObject(hdc, brush.get());
            w32::SetBkMode(hdc, w32::TRANSPARENT);
            cp_w32::Rectangle(hdc, bounds.left, bounds.top, bounds.right, bounds.bottom);
            if !old_b.is_null() {
                w32::SelectObject(hdc, old_b);
            }

            if self.display_color == CLR_DEFAULT && self.props.allow_transparent != 0 {
                let old_f = w32::SelectObject(hdc, w32::GetStockObject(w32::DEFAULT_GUI_FONT));
                w32::SetTextColor(
                    hdc,
                    if disabled {
                        w32::GetSysColor(cp_w32::COLOR_BTNSHADOW)
                    } else {
                        0
                    },
                );
                let w_trans = edk::ui::to_wide_nul("透明");
                w32::DrawTextW(
                    hdc,
                    w_trans.as_ptr(),
                    -1,
                    &mut bounds,
                    w32::DT_SINGLELINE | w32::DT_VCENTER | w32::DT_CENTER,
                );
                if !old_f.is_null() {
                    w32::SelectObject(hdc, old_f);
                }
            }
            if (state & cp_w32::ODS_FOCUS) != 0 {
                cp_w32::InflateRect(&mut bounds, -1, -1);
                cp_w32::DrawFocusRect(hdc, &bounds);
            }
        }
    }
}

unsafe fn color_picker_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    // Reflected WM_DRAWITEM from parent
    if msg == reflect_msg(w32::WM_DRAWITEM) {
        if lparam == 0 {
            return None;
        }
        let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
        if dis.hdc.is_null() {
            return None;
        }
        mark_reflected_handled(hwnd, msg);
        let st = &*(state_raw as *const ColorPickerState);
        st.paint_button(dis.hdc, dis.rc_item, dis.item_state);
        return Some(1);
    }

    match msg {
        w32::WM_LBUTTONUP => {
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const ColorPickerState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            // Dispatch common event -2 (鼠标左键被放开) with veto support before opening popup.
            if !in_design && form_id != 0 {
                let x = ((lparam as u16) as i16) as i32;
                let y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
                let (handled, has_ret, ret) = fire_unit_event_full(
                    form_id,
                    unit_id,
                    -2,
                    &[x, y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            if !in_design {
                let (should_open, display_color, allow_trans) = {
                    let st = &mut *(state_raw as *mut ColorPickerState);
                    if !st.popup_active {
                        st.popup_active = true;
                        (true, st.display_color, st.props.allow_transparent != 0)
                    } else {
                        (false, 0, false)
                    }
                };
                if should_open {
                    let mut rc = w32::RECT::default();
                    w32::GetWindowRect(hwnd, &mut rc);
                    w32::InvalidateRect(hwnd, ptr::null(), 0);
                    if !ColorPopupWindow::open(
                        w32::POINT {
                            x: rc.left,
                            y: rc.bottom,
                        },
                        display_color,
                        hwnd,
                        allow_trans,
                    ) {
                        if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                            let st = &mut *(state_raw as *mut ColorPickerState);
                            st.popup_active = false;
                            w32::InvalidateRect(hwnd, ptr::null(), 0);
                        }
                    } else {
                        let parent = w32::GetParent(hwnd);
                        if !parent.is_null() {
                            w32::SendMessageW(
                                parent,
                                cp_w32::K_MSG_COLOR_DROP_DOWN,
                                display_color as usize,
                                cp_w32::GetDlgCtrlID(hwnd) as isize,
                            );
                        }
                    }
                }
            }
            Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam))
        }

        cp_w32::K_MSG_COLOR_SEL_END_OK => {
            let selected = wparam as u32;
            let (in_design, form_id, unit_id) = {
                let st = &mut *(state_raw as *mut ColorPickerState);
                st.popup_active = false;
                st.set_display_color(selected);
                if !st.in_design_mode {
                    st.props.color = selected;
                }
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 0, &[]); // 颜色被改变
            }
            if w32::IsWindow(hwnd) != 0 {
                let parent = w32::GetParent(hwnd);
                if !parent.is_null() {
                    let ctrl_id = cp_w32::GetDlgCtrlID(hwnd) as isize;
                    w32::SendMessageW(
                        parent,
                        cp_w32::K_MSG_COLOR_CLOSE_UP,
                        selected as usize,
                        ctrl_id,
                    );
                    w32::SendMessageW(
                        parent,
                        cp_w32::K_MSG_COLOR_SEL_END_OK,
                        selected as usize,
                        ctrl_id,
                    );
                }
            }
            Some(1)
        }

        cp_w32::K_MSG_COLOR_SEL_END_CANCEL => {
            let clr = wparam as u32;
            {
                let st = &mut *(state_raw as *mut ColorPickerState);
                st.popup_active = false;
                st.set_display_color(clr);
            }
            let parent = w32::GetParent(hwnd);
            if !parent.is_null() {
                let ctrl_id = cp_w32::GetDlgCtrlID(hwnd) as isize;
                w32::SendMessageW(parent, cp_w32::K_MSG_COLOR_CLOSE_UP, clr as usize, ctrl_id);
                w32::SendMessageW(
                    parent,
                    cp_w32::K_MSG_COLOR_SEL_END_CANCEL,
                    clr as usize,
                    ctrl_id,
                );
            }
            Some(1)
        }

        cp_w32::K_MSG_COLOR_SEL_CHANGE => Some(1),

        w32::WM_PRINTCLIENT => {
            if wparam != 0 {
                let mut rc = w32::RECT::default();
                w32::GetClientRect(hwnd, &mut rc);
                let state = if w32::IsWindowEnabled(hwnd) != 0 {
                    0
                } else {
                    cp_w32::ODS_DISABLED
                };
                let st = &*(state_raw as *const ColorPickerState);
                st.paint_button(wparam as Handle, rc, state);
            }
            Some(0)
        }

        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}

unsafe fn color_picker_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut ColorPickerState);
        st.hwnd = ptr::null_mut();
    }
}

// `ITF_*` Component Callbacks

#[allow(clippy::too_many_arguments)]
pub(super) unsafe extern "system" fn create_color_picker(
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
    let mut props = ColorPickerProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    if props.allow_transparent == 0 && props.color == CLR_DEFAULT {
        props.color = 0;
    }
    let display_color = props.color;
    let in_design = bl_in_design_mode != 0;

    let style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | cp_w32::BS_OWNERDRAW;
    let hwnd = create_window_utf8(
        0,
        "Button",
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

    let state = Box::new(ColorPickerState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design,
        props,
        display_color,
        popup_active: false,
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        COLOR_PICKER_KIND_TAG,
        state,
        Some(color_picker_msg_handler),
        None,
        Some(color_picker_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

pub(super) unsafe extern "system" fn notify_property_changed_color_picker(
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
    ui_host::with_unit_state::<ColorPickerState, Bool>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        if index == 0 {
            st.props.color = val.color;
            let effective = if st.props.allow_transparent == 0 && val.color == CLR_DEFAULT {
                0
            } else {
                val.color
            };
            st.set_display_color(effective);
        } else if index == 1 {
            st.props.allow_transparent = if val.bool_val != 0 { 1 } else { 0 };
            if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
        }
        0
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn get_property_data_color_picker(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<ColorPickerState, Bool>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        match index {
            0 => out_ref.color = st.props.color,
            1 => out_ref.bool_val = if st.props.allow_transparent != 0 { 1 } else { 0 },
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

pub(super) unsafe extern "system" fn get_all_property_data_color_picker(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<ColorPickerState, Handle>(h_unit, COLOR_PICKER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(16);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}
