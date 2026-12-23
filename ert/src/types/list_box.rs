//! 数据类型 14「列表框」 (ListBox)
//! helpers, UTF-8 `*W` text readers, and all 18 ListBox member command backing functions
//! (11 of which are also reused directly by `ChkListBox`).

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBrush, ScopedHFont};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

const KIND_TAG_LIST_BOX: u32 = 0x4B00_000E;

#[cfg(windows)]
pub(crate) const LBS_NOTIFY: u32 = 0x0001;
#[cfg(windows)]
pub(crate) const LBS_SORT: u32 = 0x0002;
#[cfg(windows)]
pub(crate) const LBS_MULTIPLESEL: u32 = 0x0008;
#[cfg(windows)]
pub(crate) const LBS_OWNERDRAWFIXED: u32 = 0x0010;
#[cfg(windows)]
pub(crate) const LBS_HASSTRINGS: u32 = 0x0040;
#[cfg(windows)]
pub(crate) const LBS_USETABSTOPS: u32 = 0x0080;
#[cfg(windows)]
pub(crate) const LBS_NOINTEGRALHEIGHT: u32 = 0x0100;
#[cfg(windows)]
pub(crate) const LBS_MULTICOLUMN: u32 = 0x0200;
#[cfg(windows)]
pub(crate) const LBS_EXTENDEDSEL: u32 = 0x0800;

#[cfg(windows)]
pub(crate) const LB_ADDSTRING: u32 = 0x0180;
#[cfg(windows)]
pub(crate) const LB_INSERTSTRING: u32 = 0x0181;
#[cfg(windows)]
pub(crate) const LB_DELETESTRING: u32 = 0x0182;
#[cfg(windows)]
pub(crate) const LB_RESETCONTENT: u32 = 0x0184;
#[cfg(windows)]
pub(crate) const LB_SETSEL: u32 = 0x0185;
#[cfg(windows)]
pub(crate) const LB_SETCURSEL: u32 = 0x0186;
#[cfg(windows)]
pub(crate) const LB_GETSEL: u32 = 0x0187;
#[cfg(windows)]
pub(crate) const LB_GETCURSEL: u32 = 0x0188;
#[cfg(windows)]
pub(crate) const LB_GETTEXT: u32 = 0x0189;
#[cfg(windows)]
pub(crate) const LB_GETTEXTLEN: u32 = 0x018A;
#[cfg(windows)]
pub(crate) const LB_GETCOUNT: u32 = 0x018B;
#[cfg(windows)]
pub(crate) const LB_SELECTSTRING: u32 = 0x018C;
#[cfg(windows)]
pub(crate) const LB_GETTOPINDEX: u32 = 0x018E;
#[cfg(windows)]
pub(crate) const LB_GETSELCOUNT: u32 = 0x0190;
#[cfg(windows)]
pub(crate) const LB_SETTOPINDEX: u32 = 0x0197;
#[cfg(windows)]
pub(crate) const LB_GETITEMRECT: u32 = 0x0198;
#[cfg(windows)]
pub(crate) const LB_GETITEMDATA: u32 = 0x0199;
#[cfg(windows)]
pub(crate) const LB_SETITEMDATA: u32 = 0x019A;
#[cfg(windows)]
pub(crate) const LB_SETCARETINDEX: u32 = 0x019E;
#[cfg(windows)]
pub(crate) const LB_GETCARETINDEX: u32 = 0x019F;
#[cfg(windows)]
pub(crate) const LB_SETITEMHEIGHT: u32 = 0x01A0;
#[cfg(windows)]
pub(crate) const LB_GETITEMHEIGHT: u32 = 0x01A1;
#[cfg(windows)]
pub(crate) const LB_ITEMFROMPOINT: u32 = 0x01A9;
#[cfg(windows)]
pub(crate) const LB_ERR: isize = -1;

#[cfg(windows)]
pub(crate) const LBN_SELCHANGE: u16 = 1;
#[cfg(windows)]
pub(crate) const LBN_DBLCLK: u16 = 2;

static PROPERTIES: [UnitProperty; 22] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("多列", "MultiCol", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("允许选择多项", "AllowMutiSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "本属性指定是否允许用户同时选择列表框中的多个列表项"),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定列表框中现行被选中列表项目的位置，位置值从0开始，-1表示现行没有被选中的列表项。如果“允许选择多项”属性为真，则本属性无效，其值恒为 -1"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
    edk::edk_unit_prop!("除去重复", "nodup", PropertyKind::BOOL, PropertyState(PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "指定是否除去从数据源中取得的重复数据列数据"),
];

static EVENTS: [EventInfo2; 2] = [
    edk::edk_event2!("列表项被选择", "如果当前所选择的列表项或区域被改变即产生此事件"),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

// Shared MFC CArchive SerializeCStringArray Wire Format & *W Text Helpers

/// Reads an exact MFC `CArchive::ReadCount` + `SerializeCString` string array.
pub(crate) fn read_string_array(rd: &mut PropReader<'_>, out: &mut Vec<String>) -> bool {
    out.clear();
    let Some(wcount) = rd.read_u16() else {
        return false;
    };
    let count: u32 = if wcount == 0xFFFF {
        let Some(c) = rd.read_u32() else {
            return false;
        };
        c
    } else {
        wcount as u32
    };
    if (count as usize) > rd.remaining() / 4 {
        return false;
    }
    out.reserve(count as usize);
    for _ in 0..count {
        let Some(s) = rd.read_string(false) else {
            out.clear();
            return false;
        };
        out.push(s);
    }
    true
}

/// Writes an exact MFC `CArchive::WriteCount` + `SerializeCString` string array.
pub(crate) fn write_string_array(wr: &mut PropWriter, items: &[String]) {
    if items.len() < 0xFFFF {
        wr.write_u16(items.len() as u16);
    } else {
        wr.write_u16(0xFFFF);
        wr.write_u32(items.len() as u32);
    }
    for s in items {
        wr.write_string(s);
    }
}

pub(crate) unsafe fn load_string_array_blob(
    target: &mut Vec<String>,
    data: *const u8,
    size: i32,
    require_at_least_one: bool,
) -> bool {
    let mut parsed = Vec::new();
    if !data.is_null() && size > 0 {
        let mut rd = PropReader::from_raw(data, size);
        if !read_string_array(&mut rd, &mut parsed) || !rd.is_ok() {
            return false;
        }
    }
    if require_at_least_one && parsed.is_empty() {
        parsed.push(String::new());
    }
    *target = parsed;
    true
}

pub(crate) fn save_string_array_blob(
    items: &[String],
    cache: &mut Vec<u8>,
    out: &mut UnitPropertyValue,
) -> Bool {
    let mut wr = PropWriter::new();
    write_string_array(&mut wr, items);
    *cache = wr.bytes().to_vec();
    out.data = UnitPropertyBinary {
        data: if cache.is_empty() {
            ptr::null_mut()
        } else {
            cache.as_mut_ptr()
        },
        data_size: cache.len() as i32,
    };
    1
}

pub(crate) unsafe fn apply_lang_cnv_string_array(
    items: &mut [String],
    fn_cnv: Option<PfnCnv>,
    param: isize,
) {
    for s in items.iter_mut() {
        ui_common::apply_lang_cnv_string(s, fn_cnv, param);
    }
}

#[cfg(windows)]
pub(crate) unsafe fn read_lb_text_utf8(hwnd: Handle, idx: i32) -> String {
    if hwnd.is_null() || idx < 0 {
        return String::new();
    }
    let len = w32::SendMessageW(hwnd, LB_GETTEXTLEN, idx as usize, 0);
    if len == LB_ERR || len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::SendMessageW(hwnd, LB_GETTEXT, idx as usize, buf.as_mut_ptr() as isize);
    if got == LB_ERR || got <= 0 {
        return String::new();
    }
    edk::ui::from_wide(&buf[..got as usize])
}

// CPIListBox v1..v3 Properties

/// Exact `CPIListBox v1..v3` wire layout (`krnl2.cpp:4127-4174`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ListBoxProps {
    pub border: i32,
    pub sorted: i32,
    pub scroll_mode: i32, // 多列
    pub line_spacing: i32,
    pub foreground: u32,
    pub background: u32,
    pub multi_select: i32,
    pub current: i32,
    pub font: Vec<u8>,
    pub item_values: Vec<u8>,
    pub items: Vec<String>,
    pub source: String,
    pub column: String,
    pub remove_duplicates: i32,
}

impl Default for ListBoxProps {
    fn default() -> Self {
        Self {
            border: 1,
            sorted: 0,
            scroll_mode: 0,
            line_spacing: 1,
            foreground: 0,
            background: 0x00FF_FFFF,
            multi_select: 0,
            current: -1,
            font: Vec::new(),
            item_values: Vec::new(),
            items: Vec::new(),
            source: String::new(),
            column: String::new(),
            remove_duplicates: 0,
        }
    }
}

impl ListBoxProps {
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
        if version > 3 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sorted = v;
        }
        if let Some(v) = rd.read_i32() {
            self.scroll_mode = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_spacing = v;
        }
        if let Some(v) = rd.read_u32() {
            self.foreground = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(v) = rd.read_i32() {
            self.multi_select = v;
        }
        if let Some(v) = rd.read_i32() {
            self.current = v;
        }
        if let Some(v) = rd.read_blob() {
            self.font = v;
        }
        if let Some(v) = rd.read_blob() {
            self.item_values = v;
        }
        if !read_string_array(&mut rd, &mut self.items) {
            self.reset();
            return false;
        }
        if version >= 2 {
            if let Some(v) = rd.read_string(false) {
                self.source = v;
            }
            if let Some(v) = rd.read_string(false) {
                self.column = v;
            }
        }
        if version >= 3 {
            if let Some(v) = rd.read_i32() {
                self.remove_duplicates = v;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(crate) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(3);
        wr.write_i32(self.border);
        wr.write_i32(self.sorted);
        wr.write_i32(self.scroll_mode);
        wr.write_i32(self.line_spacing);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_i32(self.multi_select);
        wr.write_i32(self.current);
        wr.write_blob(&self.font);
        wr.write_blob(&self.item_values);
        write_string_array(wr, &self.items);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
        wr.write_i32(self.remove_duplicates);
    }
}

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct ListBoxState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    refreshing_source: bool,
    props: ListBoxProps,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    items_archive_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
}

#[cfg(windows)]
impl ListBoxState {
    fn rebuild_back_brush(&mut self) {
        let clr = ui_common::resolve_back_color(self.props.background);
        self.back_brush.reset(unsafe { w32::CreateSolidBrush(clr) });
    }

    fn apply_font(&mut self) {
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
}

#[cfg(windows)]
unsafe fn list_box_msg_handler(
    state_ptr: *mut c_void,
    _hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let st_raw = state_ptr as *mut ListBoxState;

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some((items, current)) = (*st_raw).binding.items(&(*st_raw).props.column, (*st_raw).props.remove_duplicates != 0) {
            (*st_raw).refreshing_source = true;
            if items != (*st_raw).props.items {
                (*st_raw).props.item_values.clear();
                w32::SendMessageW(_hwnd, LB_RESETCONTENT, 0, 0);
                for item in &items {
                    let wide = edk::ui::to_wide_nul(item);
                    w32::SendMessageW(_hwnd, LB_ADDSTRING, 0, wide.as_ptr() as isize);
                }
                (*st_raw).props.items = items;
            }
            (*st_raw).props.current = current;
            if (*st_raw).props.multi_select == 1 {
                if current >= 0 { w32::SendMessageW(_hwnd, LB_SETCARETINDEX, current as usize, 0); }
            } else {
                w32::SendMessageW(_hwnd, LB_SETCURSEL, current as usize, 0);
            }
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
                LBN_SELCHANGE => {
                    if !refreshing {
                        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                    }
                    return Some(0);
                }
                LBN_DBLCLK => {
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, 1, &[]);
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

    if msg == 0x806F || msg == 0x8070 || msg == 0x8076 {
        return Some(0);
    }
    None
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
    let mut props = ListBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | LBS_NOTIFY
        | LBS_USETABSTOPS
        | LBS_NOINTEGRALHEIGHT;
    if props.sorted == 1 && props.source.is_empty() {
        style |= LBS_SORT;
    }
    style |= if props.scroll_mode == 1 {
        w32::WS_HSCROLL | LBS_MULTICOLUMN
    } else {
        w32::WS_VSCROLL
    };
    if props.multi_select == 1 {
        style |= LBS_EXTENDEDSEL;
    }

    let mut state = Box::new(ListBoxState {
        hwnd: ptr::null_mut(),
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        refreshing_source: false,
        props,
        font_handle: ScopedHFont::default(),
        back_brush: ScopedHBrush::default(),
        items_archive_cache: Vec::new(),
        binding: RecordBinding::default(),
        source_cache: Vec::new(),
        column_cache: Vec::new(),
    });
    state.rebuild_back_brush();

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
    state.hwnd = hwnd;
    state.apply_font();

    let base_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
    if base_h != LB_ERR {
        let h_val = 1.max((base_h as i32) + state.props.line_spacing);
        w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
    }

    let val_count = state.props.item_values.len() / 4;
    for (i, item) in state.props.items.iter().enumerate() {
        let witem = edk::ui::to_wide_nul(item);
        let idx = w32::SendMessageW(hwnd, LB_ADDSTRING, 0, witem.as_ptr() as isize);
        if idx >= 0 && i < val_count {
            let mut bytes = [0u8; 4];
            bytes.copy_from_slice(&state.props.item_values[i * 4..i * 4 + 4]);
            let val = i32::from_le_bytes(bytes);
            w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val as isize);
        }
    }

    let last = (state.props.items.len() as i32) - 1;
    state.props.current = (-1).max(last.min(state.props.current));
    if state.props.multi_select != 1 {
        w32::SendMessageW(hwnd, LB_SETCURSEL, (state.props.current as isize) as usize, 0);
    } else if last >= 0 {
        w32::SendMessageW(hwnd, LB_SETCARETINDEX, 0, 0);
    }
    ui_common::apply_control_border(hwnd, state.props.border);

    state.binding = RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        KIND_TAG_LIST_BOX,
        state,
        Some(list_box_msg_handler),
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *mut ListBoxState;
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
        1 | 2 | 7 => {
            let nv = if val.bool_val != 0 { 1 } else { 0 };
            let field = match index {
                1 => &mut st.props.sorted,
                2 => &mut st.props.scroll_mode,
                _ => &mut st.props.multi_select,
            };
            if *field == nv {
                return 0;
            }
            *field = nv;
            return 1;
        }
        3 => {
            let cur_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
            let base = if cur_h != LB_ERR {
                (cur_h as i32) - st.props.line_spacing
            } else {
                14
            };
            st.props.line_spacing = val.int_val.clamp(0, 0x7FFF);
            let h_val = 1.max(base + st.props.line_spacing);
            w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        4 => {
            st.props.foreground = val.color;
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        5 => {
            st.props.background = val.color;
            st.rebuild_back_brush();
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        6 => {
            if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                return 0;
            }
            let cur_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
            let base = if cur_h != LB_ERR {
                (cur_h as i32) - st.props.line_spacing
            } else {
                14
            };
            w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, 1.max(base) as isize);
            st.apply_font();
            let new_h = w32::SendMessageW(hwnd, LB_GETITEMHEIGHT, 0, 0);
            if new_h != LB_ERR {
                let h_val = 1.max((new_h as i32) + st.props.line_spacing);
                w32::SendMessageW(hwnd, LB_SETITEMHEIGHT, 0, h_val as isize);
            }
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        8 => {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            st.props.current = (-1).max(val.int_val.min(cnt - 1));
            if st.props.multi_select == 0 {
                w32::SendMessageW(hwnd, LB_SETCURSEL, (st.props.current as isize) as usize, 0);
            }
        }
        9 => {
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
        10 => {
            if !ui_common::set_blob_from_prop(&mut st.props.item_values, val) {
                return 0;
            }
            return 1;
        }
        11 => {
            st.props.source = ui_common::cstr_to_string(val.text);
            st.binding.set_source(&st.props.source);
        }
        12 => {
            st.props.column = ui_common::cstr_to_string(val.text);
            st.binding.refresh();
        }
        13 => {
            st.props.remove_duplicates = if val.bool_val != 0 { 1 } else { 0 };
            st.binding.refresh();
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *mut ListBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let out = &mut *out_ptr;

    match index {
        0 => out.int_val = st.props.border,
        1 => out.bool_val = if st.props.sorted != 0 { 1 } else { 0 },
        2 => out.bool_val = if st.props.scroll_mode != 0 { 1 } else { 0 },
        3 => out.int_val = st.props.line_spacing,
        4 => out.color = st.props.foreground,
        5 => out.color = st.props.background,
        6 => {
            out.data = UnitPropertyBinary {
                data: if st.props.font.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.font.as_mut_ptr()
                },
                data_size: st.props.font.len() as i32,
            };
        }
        7 => out.bool_val = if st.props.multi_select != 0 { 1 } else { 0 },
        8 => {
            if !st.in_design_mode && st.props.multi_select == 0 {
                st.props.current = w32::SendMessageW(st.hwnd, LB_GETCURSEL, 0, 0) as i32;
            }
            out.int_val = if !st.in_design_mode && st.props.multi_select != 0 {
                -1
            } else {
                st.props.current
            };
        }
        9 => return save_string_array_blob(&st.props.items, &mut st.items_archive_cache, out),
        10 => {
            out.data = UnitPropertyBinary {
                data: if st.props.item_values.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.item_values.as_mut_ptr()
                },
                data_size: st.props.item_values.len() as i32,
            };
        }
        11 => out.text = ui_common::write_cstring_cache(&mut st.source_cache, &st.props.source),
        12 => out.text = ui_common::write_cstring_cache(&mut st.column_cache, &st.props.column),
        13 => out.bool_val = if st.props.remove_duplicates != 0 { 1 } else { 0 },
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_LIST_BOX) as *const ListBoxState;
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
    let mut p = ListBoxProps::default();
    if !p.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// ListBox Member Command Implementations (18 methods; 11 reused by ChkListBox)

#[cfg(windows)]
pub(crate) fn resolve_unit_ref_hwnd(unit: UnitRef) -> Handle {
    let h = ui_host::resolve_unit_hwnd(unit.form_id, unit.unit_id, true);
    if !h.is_null() {
        return h;
    }
    #[cfg(target_pointer_width = "64")]
    let raw = (((unit.unit_id as u64) << 32) | (unit.form_id as u64)) as usize as Handle;
    #[cfg(target_pointer_width = "32")]
    let raw = (unit.form_id as usize) as Handle;
    if !raw.is_null()
        && ui_host::find_hunit_by_hwnd(raw) != 0
        && unsafe { w32::IsWindow(raw) } != 0
    {
        return raw;
    }
    ptr::null_mut()
}

pub(crate) fn lb_get_top_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0) as i32 }
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        -1
    }
}

pub(crate) fn lb_set_top_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe { w32::SendMessageW(hwnd, LB_SETTOPINDEX, idx as isize as usize, 0) != LB_ERR }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 }
        } else {
            0
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn lb_get_item_data(unit: UnitRef, idx: i32) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { w32::SendMessageW(hwnd, LB_GETITEMDATA, idx as usize, 0) as i32 };
            }
        }
        -1
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        -1
    }
}

pub(crate) fn lb_set_item_data(unit: UnitRef, idx: i32, data: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as isize as usize, data as isize) != LB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, data);
        false
    }
}

pub(crate) fn lb_get_item_text(unit: UnitRef, idx: i32) -> String {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { read_lb_text_utf8(hwnd, idx) };
            }
        }
        String::new()
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        String::new()
    }
}

pub(crate) fn lb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
            let top_idx = w32::SendMessageW(hwnd, LB_GETTOPINDEX, 0, 0);
            let caret_idx = w32::SendMessageW(hwnd, LB_GETCARETINDEX, 0, 0);
            let str_old = read_lb_text_utf8(hwnd, idx);
            if text != str_old {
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
                    w32::SendMessageW(hwnd, LB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCURSEL, cur_sel as usize, 0);
                }
                if top_idx != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETTOPINDEX, top_idx as usize, 0);
                }
                if caret_idx != LB_ERR {
                    w32::SendMessageW(hwnd, LB_SETCARETINDEX, caret_idx as usize, 1);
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

pub(crate) fn lb_get_sel_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return 0;
        }
        let st = unsafe { ui_common::get_window_style(hwnd) };
        if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, LB_GETSELCOUNT, 0, 0) };
            if cnt == LB_ERR { 0 } else { cnt as i32 }
        } else if unsafe { w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0) } != LB_ERR {
            1
        } else {
            0
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        0
    }
}

pub(crate) fn lb_get_sel_items(unit: UnitRef) -> Vec<i32> {
    let mut items = Vec::new();
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                let st = ui_common::get_window_style(hwnd);
                if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                    let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0);
                    for i in 0..cnt {
                        if w32::SendMessageW(hwnd, LB_GETSEL, i as usize, 0) > 0 {
                            items.push(i as i32);
                        }
                    }
                } else {
                    let sel = w32::SendMessageW(hwnd, LB_GETCURSEL, 0, 0);
                    if sel != LB_ERR {
                        items.push(sel as i32);
                    }
                }
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
    items
}

pub(crate) fn lb_is_selected(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            unsafe {
                let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
                idx < cnt && w32::SendMessageW(hwnd, LB_GETSEL, idx as usize, 0) > 0
            }
        } else {
            false
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_select(unit: UnitRef, idx: i32, sel: Option<bool>) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, LB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let b_sel = sel.unwrap_or(true);
            let st = ui_common::get_window_style(hwnd);
            let r = if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                w32::SendMessageW(hwnd, LB_SETSEL, if b_sel { 1 } else { 0 }, idx as isize)
            } else {
                let w = if b_sel { idx as usize } else { (-1isize) as usize };
                w32::SendMessageW(hwnd, LB_SETCURSEL, w, 0)
            };
            r != LB_ERR
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, sel);
        false
    }
}

pub(crate) fn lb_get_caret_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, LB_GETCARETINDEX, 0, 0) as i32 }
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
        -1
    }
}

pub(crate) fn lb_set_caret_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return false;
        }
        unsafe {
            let st = ui_common::get_window_style(hwnd);
            let r = if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
                w32::SendMessageW(hwnd, LB_SETCARETINDEX, idx as isize as usize, 1)
            } else {
                w32::SendMessageW(hwnd, LB_SETCURSEL, idx as isize as usize, 0)
            };
            r != LB_ERR
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_add_string(unit: UnitRef, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe { w32::SendMessageW(hwnd, LB_ADDSTRING, 0, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val);
            }
            idx as i32
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, text, data);
        -1
    }
}

pub(crate) fn lb_insert_string(unit: UnitRef, pos: i32, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || pos < 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx =
            unsafe { w32::SendMessageW(hwnd, LB_INSERTSTRING, pos as usize, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, LB_SETITEMDATA, idx as usize, val);
            }
            idx as i32
        } else {
            -1
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, pos, text, data);
        -1
    }
}

pub(crate) fn lb_delete_string(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe { w32::SendMessageW(hwnd, LB_DELETESTRING, idx as isize as usize, 0) != LB_ERR }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn lb_clear(unit: UnitRef) {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::SendMessageW(hwnd, LB_RESETCONTENT, 0, 0);
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

pub(crate) fn lb_sel_item(unit: UnitRef, text: &str) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let st = unsafe { ui_common::get_window_style(hwnd) };
        if (st & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        unsafe {
            w32::SendMessageW(
                hwnd,
                LB_SELECTSTRING,
                (-1isize) as usize,
                wtxt.as_ptr() as isize,
            ) as i32
        }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, text);
        -1
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = ListBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(14);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("列表框"),
    eg_name: edk::cstr!("ListBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 269,
    event_count: 2,
    event_begin: EVENTS.as_ptr(),
    property_count: 22,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
