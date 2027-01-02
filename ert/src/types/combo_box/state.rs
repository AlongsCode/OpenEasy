//! Win32 `ComboBox` 运行时状态与窗口消息处理。

use core::ffi::c_void;

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, ScopedHBrush, ScopedHFont};
use crate::types::data_src::{self, RecordBinding};

use super::props::ComboBoxProps;
use super::{
    CBN_CLOSEUP, CBN_DBLCLK, CBN_DROPDOWN, CBN_EDITCHANGE, CBN_KILLFOCUS, CBN_SELENDOK,
    CBN_SETFOCUS, CB_ADDSTRING, CB_RESETCONTENT, CB_SETCURSEL, CB_SETEDITSEL,
    K_MSG_COMBO_SEL_COMMITTED,
};

#[inline]
pub(super) fn make_lparam(lo: i32, hi: i32) -> isize {
    (((lo as u16) as u32) | (((hi as u16) as u32) << 16)) as usize as isize
}

pub(super) struct ComboBoxState {
    pub binding: RecordBinding,
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub refreshing_source: bool,
    pub props: ComboBoxProps,
    pub font_handle: ScopedHFont,
    pub back_brush: ScopedHBrush,
    pub items_archive_cache: Vec<u8>,
    pub text_cache: Vec<u8>,
    pub sel_text_cache: Vec<u8>,
    pub source_cache: Vec<u8>,
    pub column_cache: Vec<u8>,
}

impl ComboBoxState {
    pub(super) fn rebuild_back_brush(&mut self) {
        let clr = ui_common::resolve_back_color(self.props.background);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(clr) });
    }

    pub(super) fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            w32::SendMessageW(self.hwnd, w32::WM_SETFONT, def_font as usize, 0);
        }
        let hf = ui_common::create_font_from_bytes(&self.props.font);
        self.font_handle.reset(hf);
        if self.font_handle.is_valid() {
            unsafe {
                w32::SendMessageW(self.hwnd, w32::WM_SETFONT, self.font_handle.get() as usize, 1);
            }
        }
    }

    pub(super) fn apply_selection(&self) {
        if self.hwnd.is_null()
            || unsafe { w32::IsWindow(self.hwnd) } == 0
            || self.props.cb_type == 2
        {
            return;
        }
        let s = 0.max(self.props.sel_start);
        let e = s + 0.max(self.props.sel_length);
        unsafe {
            w32::SendMessageW(self.hwnd, CB_SETEDITSEL, 0, make_lparam(s, e));
        }
    }
}

pub(super) unsafe fn combo_box_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let st_raw = state_ptr as *mut ComboBoxState;

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some((items, current)) = (*st_raw)
            .binding
            .items(&(*st_raw).props.column, (*st_raw).props.remove_duplicates != 0)
        {
            (*st_raw).refreshing_source = true;
            if items != (*st_raw).props.items {
                (*st_raw).props.item_values.clear();
                w32::SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
                for item in &items {
                    let wide = edk::ui::to_wide_nul(item);
                    w32::SendMessageW(hwnd, CB_ADDSTRING, 0, wide.as_ptr() as isize);
                }
                (*st_raw).props.items = items;
            }
            (*st_raw).props.current = current;
            w32::SendMessageW(hwnd, CB_SETCURSEL, current as usize, 0);
            (*st_raw).refreshing_source = false;
        }
        return Some(0);
    }
    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if orig == w32::WM_COMMAND {
            let notify_code = edk::ui::win32::hiword(wparam);
            let (in_design, refreshing, form_id, unit_id) = {
                let s = &*st_raw;
                (s.in_design_mode, s.refreshing_source, s.form_id, s.unit_id)
            };
            if in_design {
                return None;
            }
            match notify_code {
                CBN_KILLFOCUS => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, -8, &[]);
                    return Some(0);
                }
                CBN_SETFOCUS => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, -7, &[]);
                    return Some(0);
                }
                CBN_CLOSEUP => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 3, &[]);
                    return Some(0);
                }
                CBN_DROPDOWN => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 2, &[]);
                    return Some(0);
                }
                CBN_DBLCLK => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 4, &[]);
                    return Some(0);
                }
                CBN_EDITCHANGE => {
                    if !refreshing {
                        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 1, &[]);
                    }
                    return Some(0);
                }
                CBN_SELENDOK => {
                    if !refreshing && !hwnd.is_null() {
                        w32::PostMessageW(hwnd, K_MSG_COMBO_SEL_COMMITTED, 0, 0);
                    }
                    return Some(0);
                }
                _ => return None,
            }
        }
        if orig >= w32::WM_CTLCOLORMSGBOX && orig <= w32::WM_CTLCOLORSTATIC {
            let hdc = wparam as Handle;
            if hdc.is_null() {
                return None;
            }
            let (fg, bg, brush) = {
                let s = &*st_raw;
                (
                    s.props.foreground & 0x00FF_FFFF,
                    ui_common::resolve_back_color(s.props.background),
                    s.back_brush.get(),
                )
            };
            w32::SetTextColor(hdc, fg);
            w32::SetBkColor(hdc, bg);
            if !brush.is_null() {
                return Some(brush as isize);
            }
            return None;
        }
        return None;
    }

    if msg == K_MSG_COMBO_SEL_COMMITTED {
        let (in_design, refreshing, form_id, unit_id) = {
            let s = &*st_raw;
            (s.in_design_mode, s.refreshing_source, s.form_id, s.unit_id)
        };
        if !refreshing && !in_design {
            let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
        }
        return Some(0);
    }

    if msg == w32::WM_ERASEBKGND {
        let (cb_type, brush) = {
            let s = &*st_raw;
            (s.props.cb_type, s.back_brush.get())
        };
        if cb_type == 0 && !brush.is_null() {
            let mut rc = w32::RECT::default();
            w32::GetClientRect(hwnd, &mut rc);
            w32::FillRect(wparam as Handle, &rc, brush);
        }
        return None;
    }

    // Avoid double-firing focus events (-7/-8) since CBN_SETFOCUS / CBN_KILLFOCUS handle them.
    if msg == w32::WM_SETFOCUS || msg == w32::WM_KILLFOCUS {
        return Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam));
    }

    if msg == 0x806F || msg == 0x8070 || msg == 0x8076 {
        return Some(0);
    }

    None
}
