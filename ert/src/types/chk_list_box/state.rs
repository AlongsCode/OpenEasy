//! Win32 `ChkListBox` 自绘、项状态维护与窗口消息处理。

use core::ffi::c_void;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, w32, ScopedHBitmap, ScopedHFont};
use crate::types::list_box::{
    read_lb_text_utf8, LBN_DBLCLK, LBN_SELCHANGE, LB_ADDSTRING, LB_DELETESTRING, LB_ERR,
    LB_GETCOUNT, LB_GETCURSEL, LB_GETITEMRECT, LB_INSERTSTRING, LB_ITEMFROMPOINT, LB_RESETCONTENT,
    LB_SETITEMHEIGHT,
};

use super::props::ChkListBoxProps;

const ODS_SELECTED: u32 = 0x0001;
const ODS_FOCUS: u32 = 0x0010;
const COLOR_HIGHLIGHT: i32 = 13;
const COLOR_HIGHLIGHTTEXT: i32 = 14;
const DFC_BUTTON: u32 = 4;
const DFCS_BUTTONCHECK: u32 = 0x0000;
const DFCS_BUTTONRADIO: u32 = 0x0004;
const DFCS_INACTIVE: u32 = 0x0100;
const DFCS_CHECKED: u32 = 0x0400;
const VK_SPACE: usize = 0x20;

#[repr(C)]
#[derive(Copy, Clone, Default)]
struct TEXTMETRICW {
    tm_height: i32,
    tm_ascent: i32,
    tm_descent: i32,
    tm_internal_leading: i32,
    tm_external_leading: i32,
    tm_ave_char_width: i32,
    tm_max_char_width: i32,
    tm_weight: i32,
    tm_overhang: i32,
    tm_digitized_aspect_x: i32,
    tm_digitized_aspect_y: i32,
    tm_first_char: u16,
    tm_last_char: u16,
    tm_default_char: u16,
    tm_break_char: u16,
    tm_italic: u8,
    tm_underlined: u8,
    tm_struck_out: u8,
    tm_pitch_and_family: u8,
    tm_char_set: u8,
}

#[allow(clashing_extern_declarations)]
#[link(name = "gdi32")]
extern "system" {
    fn GetTextMetricsW(hdc: Handle, lptm: *mut TEXTMETRICW) -> i32;
}

#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn DrawFrameControl(hdc: Handle, lprc: *mut w32::RECT, u_type: u32, u_state: u32) -> i32;
    fn DrawFocusRect(hdc: Handle, lprc: *const w32::RECT) -> i32;
    pub(super) fn LoadImageW(
        hinst: Handle,
        name: *const u16,
        u_type: u32,
        cx: i32,
        cy: i32,
        fu_load: u32,
    ) -> Handle;
}

#[derive(Copy, Clone, Debug)]
pub(super) struct ChkItemState {
    pub checked: bool,
    pub enabled: bool,
}

impl Default for ChkItemState {
    fn default() -> Self {
        Self {
            checked: false,
            enabled: true,
        }
    }
}

pub(super) struct ChkListBoxState {
    pub hwnd: Handle,
    pub form_id: u32,
    pub unit_id: u32,
    pub in_design_mode: bool,
    pub props: ChkListBoxProps,
    pub font_handle: ScopedHFont,
    pub radio_glyphs: ScopedHBitmap,
    pub item_archive_cache: Vec<u8>,
    pub states: Vec<ChkItemState>,
}

impl ChkListBoxState {
    fn calc_base_item_height(&self) -> i32 {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return 16;
        }
        unsafe {
            let hdc = w32::GetDC(self.hwnd);
            if hdc.is_null() {
                return 16;
            }
            let hf = if self.font_handle.is_valid() {
                self.font_handle.get()
            } else {
                w32::GetStockObject(w32::DEFAULT_GUI_FONT)
            };
            let old = w32::SelectObject(hdc, hf);
            let mut tm = TEXTMETRICW::default();
            GetTextMetricsW(hdc, &mut tm);
            if !old.is_null() {
                w32::SelectObject(hdc, old);
            }
            w32::ReleaseDC(self.hwnd, hdc);
            16.max(tm.tm_height + 2)
        }
    }

    pub(super) fn update_item_height(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let h = 16.max(self.calc_base_item_height() + self.props.row_extra);
        unsafe {
            w32::SendMessageW(self.hwnd, LB_SETITEMHEIGHT, 0, h as isize);
        }
    }

    pub(super) fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let hf = ui_common::create_font_from_bytes(&self.props.font);
        self.font_handle.reset(hf);
        let chosen = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            unsafe { w32::GetStockObject(w32::DEFAULT_GUI_FONT) }
        };
        unsafe {
            w32::SendMessageW(self.hwnd, w32::WM_SETFONT, chosen as usize, 0);
        }
        self.update_item_height();
        unsafe {
            w32::InvalidateRect(self.hwnd, ptr::null(), 1);
        }
    }

    pub(super) fn sync_states_size(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let cnt = unsafe { w32::SendMessageW(self.hwnd, LB_GETCOUNT, 0, 0) };
        let n = if cnt > 0 { cnt as usize } else { 0 };
        if self.states.len() != n {
            self.states.resize(n, ChkItemState::default());
        }
    }

    pub(super) fn is_checked(&self, idx: i32) -> bool {
        idx >= 0 && (idx as usize) < self.states.len() && self.states[idx as usize].checked
    }

    pub(super) fn is_enabled(&self, idx: i32) -> bool {
        idx >= 0 && (idx as usize) < self.states.len() && self.states[idx as usize].enabled
    }

    pub(super) fn set_check(&mut self, idx: i32, chk: bool) {
        self.sync_states_size();
        if idx < 0 || (idx as usize) >= self.states.len() {
            return;
        }
        if self.props.only_pick_one != 0 && chk {
            for (i, st) in self.states.iter_mut().enumerate() {
                st.checked = i == (idx as usize);
            }
        } else {
            self.states[idx as usize].checked = chk;
        }
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            unsafe {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
        }
    }

    pub(super) fn set_enabled(&mut self, idx: i32, en: bool) {
        self.sync_states_size();
        if idx < 0 || (idx as usize) >= self.states.len() {
            return;
        }
        self.states[idx as usize].enabled = en;
        if !self.hwnd.is_null() && unsafe { w32::IsWindow(self.hwnd) } != 0 {
            unsafe {
                let mut rc = w32::RECT::default();
                if w32::SendMessageW(
                    self.hwnd,
                    LB_GETITEMRECT,
                    idx as usize,
                    (&mut rc as *mut w32::RECT) as isize,
                ) != LB_ERR
                {
                    w32::InvalidateRect(self.hwnd, &rc, 0);
                } else {
                    w32::InvalidateRect(self.hwnd, ptr::null(), 0);
                }
            }
        }
    }

    /// Toggles `idx` on user interaction. Returns `Some((form_id, unit_id))` when Event[1] should fire.
    fn toggle_item_by_user(&mut self, idx: i32) -> Option<(u32, u32)> {
        self.sync_states_size();
        if idx < 0 || (idx as usize) >= self.states.len() {
            return None;
        }
        if unsafe { w32::IsWindowEnabled(self.hwnd) } == 0 || !self.states[idx as usize].enabled {
            return None;
        }
        let was_checked = self.states[idx as usize].checked;
        let changed = if self.props.only_pick_one != 0 {
            if !was_checked {
                for (i, st) in self.states.iter_mut().enumerate() {
                    st.checked = i == (idx as usize);
                }
                true
            } else {
                false
            }
        } else {
            self.states[idx as usize].checked = !was_checked;
            true
        };
        if changed {
            unsafe {
                w32::InvalidateRect(self.hwnd, ptr::null(), 0);
            }
            if !self.in_design_mode {
                return Some((self.form_id, self.unit_id));
            }
        }
        None
    }

    unsafe fn draw_item(&mut self, dis: &w32::DRAWITEMSTRUCT) {
        if dis.hdc.is_null() || (dis.item_id as i32) < 0 {
            return;
        }
        self.sync_states_size();
        let idx = dis.item_id as i32;
        let item_enabled = (w32::IsWindowEnabled(self.hwnd) != 0) && self.is_enabled(idx);
        let selected = (dis.item_state & ODS_SELECTED) != 0;
        let checked = self.is_checked(idx);

        let hdc = dis.hdc;
        let rc_item = dis.rc_item;

        let bg = w32::GetSysColor(if selected && item_enabled {
            COLOR_HIGHLIGHT
        } else {
            w32::COLOR_WINDOW
        });
        let fg = if item_enabled {
            w32::GetSysColor(if selected {
                COLOR_HIGHLIGHTTEXT
            } else {
                w32::COLOR_WINDOWTEXT
            })
        } else {
            w32::GetSysColor(w32::COLOR_GRAYTEXT)
        };

        let hbr = w32::CreateSolidBrush(bg);
        if !hbr.is_null() {
            w32::FillRect(hdc, &rc_item, hbr);
            w32::DeleteObject(hbr);
        }

        let item_h = rc_item.bottom - rc_item.top;
        const GLYPH_SIZE: i32 = 13;
        const CHECK_AREA_W: i32 = 18;

        if self.props.only_pick_one != 0 && self.radio_glyphs.is_valid() {
            const BMP_GLYPH: i32 = 11;
            let mem_dc = w32::CreateCompatibleDC(hdc);
            if !mem_dc.is_null() {
                let old_bmp = w32::SelectObject(mem_dc, self.radio_glyphs.get());
                let gy = rc_item.top + 0.max((item_h - BMP_GLYPH) / 2);
                w32::BitBlt(
                    hdc,
                    rc_item.left + 2,
                    gy,
                    BMP_GLYPH,
                    BMP_GLYPH,
                    mem_dc,
                    if checked { BMP_GLYPH } else { 0 },
                    0,
                    w32::SRCCOPY,
                );
                if !old_bmp.is_null() {
                    w32::SelectObject(mem_dc, old_bmp);
                }
                w32::DeleteDC(mem_dc);
            }
        } else {
            let gy = rc_item.top + 0.max((item_h - GLYPH_SIZE) / 2);
            let mut rc_chk = w32::RECT {
                left: rc_item.left + 2,
                top: gy,
                right: rc_item.left + 2 + GLYPH_SIZE,
                bottom: gy + GLYPH_SIZE,
            };
            let mut flags = if self.props.only_pick_one != 0 {
                DFCS_BUTTONRADIO
            } else {
                DFCS_BUTTONCHECK
            };
            if checked {
                flags |= DFCS_CHECKED;
            }
            if !item_enabled {
                flags |= DFCS_INACTIVE;
            }
            DrawFrameControl(hdc, &mut rc_chk, DFC_BUTTON, flags);
        }

        let text = read_lb_text_utf8(self.hwnd, idx);
        let wtxt = edk::ui::to_wide_nul(&text);
        let mut rc_text = rc_item;
        rc_text.left += CHECK_AREA_W;

        let hf = if self.font_handle.is_valid() {
            self.font_handle.get()
        } else {
            w32::GetStockObject(w32::DEFAULT_GUI_FONT)
        };
        let old_font = w32::SelectObject(hdc, hf);
        let old_bk = w32::SetBkMode(hdc, w32::TRANSPARENT);
        let old_fg = w32::SetTextColor(hdc, fg);
        w32::DrawTextW(
            hdc,
            wtxt.as_ptr(),
            -1,
            &mut rc_text,
            w32::DT_LEFT | w32::DT_VCENTER | w32::DT_SINGLELINE | w32::DT_NOPREFIX,
        );
        w32::SetTextColor(hdc, old_fg);
        w32::SetBkMode(hdc, old_bk);
        if !old_font.is_null() {
            w32::SelectObject(hdc, old_font);
        }

        if (dis.item_state & ODS_FOCUS) != 0 {
            let mut rc_focus = rc_item;
            rc_focus.left += CHECK_AREA_W - 1;
            DrawFocusRect(hdc, &rc_focus);
        }
    }
}

pub(super) unsafe fn chk_list_box_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let st_raw = state_ptr as *mut ChkListBoxState;

    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if orig == w32::WM_DRAWITEM {
            if lparam == 0 {
                return None;
            }
            let dis = &*(lparam as *const w32::DRAWITEMSTRUCT);
            if dis.hdc.is_null() {
                return None;
            }
            (*st_raw).draw_item(dis);
            return Some(1);
        }
        if orig == w32::WM_COMMAND {
            let notify_code = edk::ui::win32::hiword(wparam);
            let (in_design, form_id, unit_id) = {
                let s = &*st_raw;
                (s.in_design_mode, s.form_id, s.unit_id)
            };
            if in_design {
                return None;
            }
            if notify_code == LBN_SELCHANGE {
                let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                return Some(0);
            }
            if notify_code == LBN_DBLCLK {
                let _ = ui_common::fire_unit_event_full(form_id, unit_id, 2, &[]);
                return Some(0);
            }
            return None;
        }
        return None;
    }

    match msg {
        LB_ADDSTRING | LB_INSERTSTRING => {
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            if lr >= 0 {
                let pos = lr as usize;
                let s = &mut *st_raw;
                if pos <= s.states.len() {
                    s.states.insert(pos, ChkItemState::default());
                } else {
                    s.sync_states_size();
                }
            }
            Some(lr)
        }
        LB_DELETESTRING => {
            let pos = wparam;
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            if lr != LB_ERR {
                let s = &mut *st_raw;
                if pos < s.states.len() {
                    s.states.remove(pos);
                }
            }
            Some(lr)
        }
        LB_RESETCONTENT => {
            (*st_raw).states.clear();
            None
        }
        w32::WM_LBUTTONDOWN | w32::WM_LBUTTONDBLCLK => {
            let pt_x = ((lparam as u16) as i16) as i32;
            let pt_y = ((((lparam as usize) >> 16) as u16) as i16) as i32;
            let (in_design, form_id, unit_id) = {
                let s = &*st_raw;
                (s.in_design_mode, s.form_id, s.unit_id)
            };
            if !in_design && form_id != 0 {
                let ev_idx = if msg == w32::WM_LBUTTONDOWN { -1 } else { -3 };
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    form_id,
                    unit_id,
                    ev_idx,
                    &[pt_x, pt_y, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }

            let lp_pt = (((pt_x as u16) as u32) | (((pt_y as u16) as u32) << 16)) as usize as isize;
            let hit = w32::SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, lp_pt);
            let outside = edk::ui::win32::hiword(hit as usize) != 0;
            let idx = edk::ui::win32::loword(hit as usize) as i32;

            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            if !outside && w32::IsWindow(hwnd) != 0 {
                let mut rc = w32::RECT::default();
                if w32::SendMessageW(
                    hwnd,
                    LB_GETITEMRECT,
                    idx as usize,
                    (&mut rc as *mut w32::RECT) as isize,
                ) != LB_ERR
                    && pt_x >= rc.left
                    && pt_x < rc.left + 18
                {
                    let fire = (*st_raw).toggle_item_by_user(idx);
                    if let Some((fid, uid)) = fire {
                        let _ = ui_common::fire_unit_event_full(fid, uid, 1, &[]);
                    }
                }
            }
            Some(lr)
        }
        w32::WM_KEYDOWN => {
            if wparam != VK_SPACE {
                return None;
            }
            let (in_design, form_id, unit_id) = {
                let s = &*st_raw;
                (s.in_design_mode, s.form_id, s.unit_id)
            };
            if !in_design && form_id != 0 {
                let (handled, has_ret, ret) = ui_common::fire_unit_event_full(
                    form_id,
                    unit_id,
                    -9,
                    &[(wparam & 0x1FFF) as i32, ui_common::current_key_modifiers()],
                );
                if w32::IsWindow(hwnd) == 0 || (handled && has_ret && ret == 0) {
                    return Some(0);
                }
            }
            let cur = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0) as i32;
            if cur >= 0 {
                let fire = (*st_raw).toggle_item_by_user(cur);
                if let Some((fid, uid)) = fire {
                    let _ = ui_common::fire_unit_event_full(fid, uid, 1, &[]);
                }
            }
            Some(0)
        }
        0x806F | 0x8076 => Some(0),
        _ => None,
    }
}
