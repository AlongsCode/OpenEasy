//! 数据类型 15「选择列表框」 (ChkListBox)
//! exact `CPIChkListBox v1` wire parity, 3 events, 5 unique + 11 shared member methods,
//! and `LangCnv`.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBitmap, ScopedHFont};
use crate::runtime::ui_host;
use crate::types::list_box::{
    apply_lang_cnv_string_array, load_string_array_blob, read_string_array,
    save_string_array_blob, write_string_array,
};

#[cfg(windows)]
use crate::runtime::ui_common::w32;
#[cfg(windows)]
use crate::types::list_box::{
    read_lb_text_utf8, LBN_DBLCLK, LBN_SELCHANGE, LBS_HASSTRINGS, LBS_MULTICOLUMN,
    LBS_NOINTEGRALHEIGHT, LBS_NOTIFY, LBS_OWNERDRAWFIXED, LBS_SORT, LBS_USETABSTOPS,
    LB_ADDSTRING, LB_DELETESTRING, LB_ERR, LB_GETCOUNT, LB_GETCURSEL, LB_GETITEMDATA,
    LB_GETITEMRECT, LB_INSERTSTRING, LB_ITEMFROMPOINT, LB_RESETCONTENT, LB_SETCURSEL,
    LB_SETITEMDATA, LB_SETITEMHEIGHT,
};

const KIND_TAG_CHK_LIST_BOX: u32 = 0x4B00_000F;

#[cfg(windows)]
const ODS_SELECTED: u32 = 0x0001;
#[cfg(windows)]
const ODS_FOCUS: u32 = 0x0010;
#[cfg(windows)]
const COLOR_HIGHLIGHT: i32 = 13;
#[cfg(windows)]
const COLOR_HIGHLIGHTTEXT: i32 = 14;
#[cfg(windows)]
const DFC_BUTTON: u32 = 4;
#[cfg(windows)]
const DFCS_BUTTONCHECK: u32 = 0x0000;
#[cfg(windows)]
const DFCS_BUTTONRADIO: u32 = 0x0004;
#[cfg(windows)]
const DFCS_INACTIVE: u32 = 0x0100;
#[cfg(windows)]
const DFCS_CHECKED: u32 = 0x0400;
#[cfg(windows)]
const VK_SPACE: usize = 0x20;

#[cfg(windows)]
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

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "gdi32")]
extern "system" {
    fn GetTextMetricsW(hdc: Handle, lptm: *mut TEXTMETRICW) -> i32;
}

#[cfg(windows)]
#[allow(clashing_extern_declarations)]
#[link(name = "user32")]
extern "system" {
    fn DrawFrameControl(hdc: Handle, lprc: *mut w32::RECT, u_type: u32, u_state: u32) -> i32;
    fn DrawFocusRect(hdc: Handle, lprc: *const w32::RECT) -> i32;
    fn LoadImageW(
        hinst: Handle,
        name: *const u16,
        u_type: u32,
        cx: i32,
        cy: i32,
        fu_load: u32,
    ) -> Handle;
}

static PROPERTIES: [UnitProperty; 17] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("多列", "MultiCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("单选", "OnlyPickOne", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定是否只允许选择一项列表项"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定列表框中现行被选中的列表项目的位置，位置值从0开始，-1表示现行没有被选中的列表项"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
];

static EVENTS: [EventInfo2; 3] = [
    edk::edk_event2!("列表项被选择", "如果当前所选择的列表项被改变即产生此事件"),
    edk::edk_event2!("选中状态被改变", ""),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

/// Exact `CPIChkListBox v1` wire layout (`krnl2.cpp:7223-7259`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ChkListBoxProps {
    pub border: i32,
    pub sort: i32,
    pub multiple_columns: i32,
    pub row_extra: i32,
    pub only_pick_one: i32,
    pub current_selection: i32,
    pub font: Vec<u8>,
    pub values: Vec<u8>,
    pub items: Vec<String>,
}

impl Default for ChkListBoxProps {
    fn default() -> Self {
        Self {
            border: 1,
            sort: 0,
            multiple_columns: 0,
            row_extra: 0,
            only_pick_one: 0,
            current_selection: -1,
            font: Vec::new(),
            values: Vec::new(),
            items: Vec::new(),
        }
    }
}

impl ChkListBoxProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    pub(crate) unsafe fn load_raw(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let Some(version) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if version > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sort = v;
        }
        if let Some(v) = rd.read_i32() {
            self.multiple_columns = v;
        }
        if let Some(v) = rd.read_i32() {
            self.row_extra = v;
        }
        if let Some(v) = rd.read_i32() {
            self.only_pick_one = v;
        }
        if let Some(v) = rd.read_i32() {
            self.current_selection = v;
        }
        if let Some(v) = rd.read_blob() {
            self.font = v;
        }
        if let Some(v) = rd.read_blob() {
            self.values = v;
        }
        if !read_string_array(&mut rd, &mut self.items) {
            self.reset();
            return false;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(crate) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.border);
        wr.write_i32(self.sort);
        wr.write_i32(self.multiple_columns);
        wr.write_i32(self.row_extra);
        wr.write_i32(self.only_pick_one);
        wr.write_i32(self.current_selection);
        wr.write_blob(&self.font);
        wr.write_blob(&self.values);
        write_string_array(wr, &self.items);
    }
}

#[cfg(windows)]
#[derive(Copy, Clone, Debug)]
struct ChkItemState {
    checked: bool,
    enabled: bool,
}

#[cfg(windows)]
impl Default for ChkItemState {
    fn default() -> Self {
        Self {
            checked: false,
            enabled: true,
        }
    }
}

#[cfg(windows)]
struct ChkListBoxState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: ChkListBoxProps,
    font_handle: ScopedHFont,
    radio_glyphs: ScopedHBitmap,
    item_archive_cache: Vec<u8>,
    states: Vec<ChkItemState>,
}

#[cfg(windows)]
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

    fn update_item_height(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let h = 16.max(self.calc_base_item_height() + self.props.row_extra);
        unsafe {
            w32::SendMessageW(self.hwnd, LB_SETITEMHEIGHT, 0, h as isize);
        }
    }

    fn apply_font(&mut self) {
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

    fn sync_states_size(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let cnt = unsafe { w32::SendMessageW(self.hwnd, LB_GETCOUNT, 0, 0) };
        let n = if cnt > 0 { cnt as usize } else { 0 };
        if self.states.len() != n {
            self.states.resize(n, ChkItemState::default());
        }
    }

    fn is_checked(&self, idx: i32) -> bool {
        idx >= 0 && (idx as usize) < self.states.len() && self.states[idx as usize].checked
    }

    fn is_enabled(&self, idx: i32) -> bool {
        idx >= 0 && (idx as usize) < self.states.len() && self.states[idx as usize].enabled
    }

    fn set_check(&mut self, idx: i32, chk: bool) {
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

    fn set_enabled(&mut self, idx: i32, en: bool) {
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

#[cfg(windows)]
unsafe fn chk_list_box_msg_handler(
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

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_unit(
    all_data: *mut Byte,
    all_data_size: i32,
    dw_style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    let mut props = ChkListBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | LBS_NOTIFY
        | LBS_OWNERDRAWFIXED
        | LBS_HASSTRINGS
        | LBS_NOINTEGRALHEIGHT
        | LBS_USETABSTOPS;
    if props.sort == 1 {
        style |= LBS_SORT;
    }
    style |= if props.multiple_columns == 1 {
        w32::WS_HSCROLL | LBS_MULTICOLUMN
    } else {
        w32::WS_VSCROLL
    };

    let radio_glyphs = ScopedHBitmap::new(LoadImageW(
        ui_common::current_hmodule(),
        1038usize as *const u16,
        w32::IMAGE_BITMAP,
        0,
        0,
        w32::LR_DEFAULTCOLOR,
    ));

    let hwnd = ui_common::create_window_utf8(
        0,
        "ListBox",
        "",
        style,
        x,
        y,
        cx,
        cy,
        parent_wnd,
        id as usize as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }

    let mut state = Box::new(ChkListBoxState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        props,
        font_handle: ScopedHFont::default(),
        radio_glyphs,
        item_archive_cache: Vec::new(),
        states: Vec::new(),
    });
    state.apply_font();

    let val_count = state.props.values.len() / 4;
    for (i, item) in state.props.items.iter().enumerate() {
        let witem = edk::ui::to_wide_nul(item);
        let idx = w32::SendMessageW(hwnd, LB_ADDSTRING, 0, witem.as_ptr() as isize);
        if idx >= 0 && i < val_count {
            let mut bytes = [0u8; 4];
            bytes.copy_from_slice(&state.props.values[i * 4..i * 4 + 4]);
            let val = i32::from_le_bytes(bytes);
            w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val as isize);
        }
    }
    state.sync_states_size();

    let last = (state.props.items.len() as i32) - 1;
    state.props.current_selection = (-1).max(last.min(state.props.current_selection));
    w32::SendMessageW(
        hwnd,
        LB_SETCURSEL,
        (state.props.current_selection as isize) as usize,
        0,
    );
    ui_common::apply_control_border(hwnd, state.props.border);

    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        KIND_TAG_CHK_LIST_BOX,
        state,
        Some(chk_list_box_msg_handler),
        None,
        None,
    )
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed(
    hunit: HUnit,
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
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let hwnd = st.hwnd;
    let val = &*value;

    match index {
        0 => {
            st.props.border = val.int_val.clamp(0, 5);
            ui_common::apply_control_border(hwnd, st.props.border);
        }
        1 => {
            let nv = if val.bool_val != 0 { 1 } else { 0 };
            let chg = st.props.sort != nv;
            st.props.sort = nv;
            return if chg { 1 } else { 0 };
        }
        2 => {
            let nv = if val.bool_val != 0 { 1 } else { 0 };
            let chg = st.props.multiple_columns != nv;
            st.props.multiple_columns = nv;
            return if chg { 1 } else { 0 };
        }
        3 => {
            st.props.row_extra = val.int_val.clamp(0, 0x7FFF);
            st.update_item_height();
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        4 => {
            let nv = if val.bool_val != 0 { 1 } else { 0 };
            if st.props.only_pick_one != nv {
                st.props.only_pick_one = nv;
                if st.props.only_pick_one == 1 {
                    for item_st in &mut st.states {
                        item_st.checked = false;
                    }
                }
                w32::InvalidateRect(hwnd, ptr::null(), 1);
            }
        }
        5 => {
            if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                return 0;
            }
            st.apply_font();
        }
        6 => {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            st.props.current_selection = (-1).max((cnt - 1).min(val.int_val));
            w32::SendMessageW(
                hwnd,
                LB_SETCURSEL,
                (st.props.current_selection as isize) as usize,
                0,
            );
        }
        7 => {
            if !load_string_array_blob(
                &mut st.props.items,
                val.data.data as *const u8,
                val.data.data_size,
                false,
            ) {
                return 0;
            }
            return 1;
        }
        8 => {
            if !ui_common::set_blob_from_prop(&mut st.props.values, val) {
                return 0;
            }
            return 1;
        }
        _ => return 0,
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    index: i32,
    out_ptr: *mut UnitPropertyValue,
) -> Bool {
    if out_ptr.is_null() {
        return 0;
    }
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let out = &mut *out_ptr;

    match index {
        0 => out.int_val = st.props.border,
        1 => out.bool_val = if st.props.sort != 0 { 1 } else { 0 },
        2 => out.bool_val = if st.props.multiple_columns != 0 { 1 } else { 0 },
        3 => out.int_val = st.props.row_extra,
        4 => out.bool_val = if st.props.only_pick_one != 0 { 1 } else { 0 },
        5 => {
            out.data = UnitPropertyBinary {
                data: if st.props.font.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.font.as_mut_ptr()
                },
                data_size: st.props.font.len() as i32,
            };
        }
        6 => {
            st.props.current_selection = w32::SendMessageW(st.hwnd, LB_GETCURSEL, 0, 0) as i32;
            out.int_val = st.props.current_selection;
        }
        7 => return save_string_array_blob(&st.props.items, &mut st.item_archive_cache, out),
        8 => {
            out.data = UnitPropertyBinary {
                data: if st.props.values.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.values.as_mut_ptr()
                },
                data_size: st.props.values.len() as i32,
            };
        }
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *const ChkListBoxState;
    if state_ptr.is_null() {
        return ptr::null_mut();
    }
    let mut wr = PropWriter::new();
    (*state_ptr).props.save(&mut wr);
    wr.to_hglobal(None)
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() {
        return ptr::null_mut();
    }
    if fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = ChkListBoxProps::default();
    if !p.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// ChkListBox-Specific Member Commands (5 unique; 11 shared live in list_box.rs)

#[cfg(windows)]
unsafe fn resolve_chk_state_ptr(unit: UnitRef) -> *mut ChkListBoxState {
    let mut hunit = ui_host::resolve_unit_handle(unit.form_id, unit.unit_id, true);
    if hunit == 0 {
        #[cfg(target_pointer_width = "64")]
        let raw = (((unit.unit_id as u64) << 32) | (unit.form_id as u64)) as usize as Handle;
        #[cfg(target_pointer_width = "32")]
        let raw = (unit.form_id as usize) as Handle;
        if !raw.is_null() && w32::IsWindow(raw) != 0 {
            hunit = ui_host::find_hunit_by_hwnd(raw);
        }
    }
    ui_host::find_unit_state_ptr(hunit, KIND_TAG_CHK_LIST_BOX) as *mut ChkListBoxState
}

pub(crate) fn clb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if state_ptr.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let hwnd = (*state_ptr).hwnd;
            if hwnd.is_null() || w32::IsWindow(hwnd) == 0 {
                return false;
            }
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
            let str_old = read_lb_text_utf8(hwnd, idx);
            if text != str_old {
                (*state_ptr).sync_states_size();
                let was_enabled = (*state_ptr).is_enabled(idx);
                let was_checked = (*state_ptr).is_checked(idx);
                let item_data = w32::SendMessageW(hwnd, LB_GETITEMDATA, idx as usize, 0);
                w32::SendMessageW(hwnd, LB_DELETESTRING, idx as usize, 0);
                let wnew = edk::ui::to_wide_nul(text);
                let new_idx = w32::SendMessageW(
                    hwnd,
                    LB_INSERTSTRING,
                    idx as usize,
                    wnew.as_ptr() as isize,
                );
                if new_idx >= 0 {
                    (*state_ptr).set_enabled(new_idx as i32, was_enabled);
                    (*state_ptr).set_check(new_idx as i32, was_checked);
                    w32::SendMessageW(hwnd, LB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCURSEL, cur_sel as usize, 0);
                }
            }
        }
        true
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, text);
        false
    }
}

pub(crate) fn clb_is_checked(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    (*state_ptr).sync_states_size();
                    return idx < cnt && (*state_ptr).is_checked(idx);
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn clb_set_check(unit: UnitRef, idx: i32, check: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    if idx < cnt {
                        (*state_ptr).set_check(idx, check.unwrap_or(true));
                        return true;
                    }
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, check);
        false
    }
}

pub(crate) fn clb_is_enabled(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    (*state_ptr).sync_states_size();
                    return idx < cnt && (*state_ptr).is_enabled(idx);
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn clb_enable(unit: UnitRef, idx: i32, enable: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let state_ptr = unsafe { resolve_chk_state_ptr(unit) };
        if !state_ptr.is_null() && idx >= 0 {
            unsafe {
                let hwnd = (*state_ptr).hwnd;
                if !hwnd.is_null() && w32::IsWindow(hwnd) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                    if idx < cnt {
                        (*state_ptr).set_enabled(idx, enable.unwrap_or(true));
                        return true;
                    }
                }
            }
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, enable);
        false
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ChkListBox,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(lang_cnv)),
                _ => None,
            }
        }
        #[cfg(not(windows))]
        {
            let _ = id;
            None
        }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(15);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("选择列表框"),
    eg_name: edk::cstr!("ChkListBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1032,
    event_count: 3,
    event_begin: EVENTS.as_ptr(),
    property_count: 17,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
