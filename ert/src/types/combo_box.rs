//! 数据类型 13「组合框」 (ComboBox)
//! UTF-8 `*W` native, exact `CPIComboBox v1..v3` wire parity, 5 events,
//! 12 member command backing functions (slots 234..245), and `LangCnv`.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter, CLR_DEFAULT};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBrush, ScopedHFont};
use crate::runtime::ui_host;
use crate::types::list_box::{
    apply_lang_cnv_string_array, load_string_array_blob, read_string_array,
    save_string_array_blob, write_string_array,
};
#[cfg(windows)]
use crate::types::list_box::resolve_unit_ref_hwnd;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

const KIND_TAG_COMBO_BOX: u32 = 0x4B00_000D;

#[cfg(windows)]
const K_MSG_COMBO_SEL_COMMITTED: u32 = 0xA711;

#[cfg(windows)]
const CBS_SIMPLE: u32 = 0x0001;
#[cfg(windows)]
const CBS_DROPDOWN: u32 = 0x0002;
#[cfg(windows)]
const CBS_DROPDOWNLIST: u32 = 0x0003;
#[cfg(windows)]
const CBS_AUTOHSCROLL: u32 = 0x0040;
#[cfg(windows)]
const CBS_SORT: u32 = 0x0100;

#[cfg(windows)]
const CB_GETEDITSEL: u32 = 0x0140;
#[cfg(windows)]
const CB_LIMITTEXT: u32 = 0x0141;
#[cfg(windows)]
const CB_SETEDITSEL: u32 = 0x0142;
#[cfg(windows)]
const CB_ADDSTRING: u32 = 0x0143;
#[cfg(windows)]
const CB_DELETESTRING: u32 = 0x0144;
#[cfg(windows)]
const CB_GETCOUNT: u32 = 0x0146;
#[cfg(windows)]
const CB_GETCURSEL: u32 = 0x0147;
#[cfg(windows)]
const CB_GETLBTEXT: u32 = 0x0148;
#[cfg(windows)]
const CB_GETLBTEXTLEN: u32 = 0x0149;
#[cfg(windows)]
const CB_INSERTSTRING: u32 = 0x014A;
#[cfg(windows)]
const CB_RESETCONTENT: u32 = 0x014B;
#[cfg(windows)]
const CB_SELECTSTRING: u32 = 0x014D;
#[cfg(windows)]
const CB_SETCURSEL: u32 = 0x014E;
#[cfg(windows)]
const CB_GETITEMDATA: u32 = 0x0150;
#[cfg(windows)]
const CB_SETITEMDATA: u32 = 0x0151;
#[cfg(windows)]
const CB_SETITEMHEIGHT: u32 = 0x0153;
#[cfg(windows)]
const CB_GETITEMHEIGHT: u32 = 0x0154;
#[cfg(windows)]
const CB_GETTOPINDEX: u32 = 0x015B;
#[cfg(windows)]
const CB_SETTOPINDEX: u32 = 0x015C;
#[cfg(windows)]
const CB_ERR: isize = -1;

#[cfg(windows)]
const CBN_DBLCLK: u16 = 2;
#[cfg(windows)]
const CBN_SETFOCUS: u16 = 3;
#[cfg(windows)]
const CBN_KILLFOCUS: u16 = 4;
#[cfg(windows)]
const CBN_EDITCHANGE: u16 = 5;
#[cfg(windows)]
const CBN_DROPDOWN: u16 = 7;
#[cfg(windows)]
const CBN_CLOSEUP: u16 = 8;
#[cfg(windows)]
const CBN_SELENDOK: u16 = 9;

static PROPERTIES: [UnitProperty; 25] = edk::edk_host_public_props![
    edk::edk_unit_prop!("类型", "style", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "注意: 修改本属性会丢失动态添加的项目(以原静态项目覆盖)", "可编辑列表式\0可编辑下拉式\0不可编辑下拉式\0"),
    edk::edk_unit_prop!("内容", "context", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定在下拉列表框编辑部分中的文本内容。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("最大文本长度", "TextLimit", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "本属性指定在下拉列表框的编辑部分所允许输入的最大文本长度，为0表示没有限制。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("起始选择位置", "SelStart", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置所选择文本的起始点；0 为位置 1 ，1 为位置 2，如此类推。如果没有文本被选中，则指出光标位置。如果设置位置时使用值 -1，则将当前光标位置移动到文本尾部。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("被选择字符数", "SelLength", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或设置所选择的字符数。如果设置字符数时使用值 -1，则选择所有文本。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("被选择文本", "SelText", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "返回或替换当前在下拉列表框编辑部分中所选择的文本。当类型为“不可编辑下拉式”时，本属性无效"),
    edk::edk_unit_prop!("自动排序", "sort", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("行间距", "RowExtra", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定各列表项目行之间的间距尺寸"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("现行选中项", "CurSel", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定下拉列表框中现行被选中的列表项目的位置，位置值从 0 开始， -1 表示现行没有被选中的列表项"),
    edk::edk_unit_prop!("列表项目", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定各列表项目"),
    edk::edk_unit_prop!("项目数值", "", PropertyKind::CUSTOMIZE, PropertyState::OS_WINDOWS, "本属性指定与各列表项目相关联的数值，该数值在程序中可以被取出或修改"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
    edk::edk_unit_prop!("除去重复", "nodup", PropertyKind::BOOL, PropertyState(PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "指定是否除去从数据源中取得的重复数据列数据"),
];

static EVENTS: [EventInfo2; 5] = [
    edk::edk_event2!("列表项被选择", ""),
    edk::edk_event2!("编辑内容被改变", ""),
    edk::edk_event2!("将弹出列表", "在将弹出组合框的列表部分之前产生此事件。在处理此事件时，可以即时填充组合框中的列表项目"),
    edk::edk_event2!("列表被关闭", "在关闭被弹出的组合框列表部分后产生此事件"),
    edk::edk_event2!("双击选择", "当使用鼠标左键在某列表项目上双击时产生此事件"),
];

#[cfg(windows)]
#[inline]
fn make_lparam(lo: i32, hi: i32) -> isize {
    (((lo as u16) as u32) | (((hi as u16) as u32) << 16)) as usize as isize
}

#[cfg(windows)]
unsafe fn read_cb_text_utf8(hwnd: Handle, idx: i32) -> String {
    if hwnd.is_null() || idx < 0 {
        return String::new();
    }
    let len = w32::SendMessageW(hwnd, CB_GETLBTEXTLEN, idx as usize, 0);
    if len == CB_ERR || len <= 0 {
        return String::new();
    }
    let mut buf = vec![0u16; (len as usize) + 1];
    let got = w32::SendMessageW(hwnd, CB_GETLBTEXT, idx as usize, buf.as_mut_ptr() as isize);
    if got == CB_ERR || got <= 0 {
        return String::new();
    }
    edk::ui::from_wide(&buf[..got as usize])
}

/// Exact `CPIComboBox v1..v3` wire layout (`krnl2.cpp:3572-3622`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ComboBoxProps {
    pub cb_type: i32, // 0=可编辑列表式, 1=可编辑下拉式, 2=不可编辑下拉式
    pub max_length: i32,
    pub sel_start: i32,
    pub sel_length: i32,
    pub sorted: i32,
    pub line_spacing: i32,
    pub foreground: u32,
    pub background: u32,
    pub current: i32,
    pub font: Vec<u8>,
    pub item_values: Vec<u8>,
    pub text: String,
    pub items: Vec<String>,
    pub source: String,
    pub column: String,
    pub remove_duplicates: i32,
}

impl Default for ComboBoxProps {
    fn default() -> Self {
        Self {
            cb_type: 1,
            max_length: 0,
            sel_start: 0,
            sel_length: 0,
            sorted: 0,
            line_spacing: 1,
            foreground: 0,
            background: 0x00FF_FFFF,
            current: -1,
            font: Vec::new(),
            item_values: Vec::new(),
            text: String::new(),
            items: Vec::new(),
            source: String::new(),
            column: String::new(),
            remove_duplicates: 0,
        }
    }
}

impl ComboBoxProps {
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
            self.cb_type = v;
        }
        if let Some(v) = rd.read_i32() {
            self.max_length = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sel_start = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sel_length = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sorted = v;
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
            self.current = v;
        }
        if let Some(v) = rd.read_blob() {
            self.font = v;
        }
        if let Some(v) = rd.read_blob() {
            self.item_values = v;
        }
        if let Some(v) = rd.read_string(false) {
            self.text = v;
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
        wr.write_i32(self.cb_type);
        wr.write_i32(self.max_length);
        wr.write_i32(self.sel_start);
        wr.write_i32(self.sel_length);
        wr.write_i32(self.sorted);
        wr.write_i32(self.line_spacing);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_i32(self.current);
        wr.write_blob(&self.font);
        wr.write_blob(&self.item_values);
        wr.write_string(&self.text);
        write_string_array(wr, &self.items);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
        wr.write_i32(self.remove_duplicates);
    }
}

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct ComboBoxState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    refreshing_source: bool,
    props: ComboBoxProps,
    font_handle: ScopedHFont,
    back_brush: ScopedHBrush,
    items_archive_cache: Vec<u8>,
    text_cache: Vec<u8>,
    sel_text_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
}

#[cfg(windows)]
impl ComboBoxState {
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

    fn apply_selection(&self) {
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

#[cfg(windows)]
unsafe fn combo_box_msg_handler(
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
        if let Some((items, current)) = (*st_raw).binding.items(&(*st_raw).props.column, (*st_raw).props.remove_duplicates != 0) {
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
    mut cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    let mut props = ComboBoxProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }

    let cb_type = match props.cb_type {
        0 => CBS_SIMPLE,
        1 => CBS_DROPDOWN,
        _ => CBS_DROPDOWNLIST,
    };
    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | w32::WS_VSCROLL
        | CBS_AUTOHSCROLL
        | cb_type;
    if props.sorted == 1 {
        style |= CBS_SORT;
    }
    if cb_type != CBS_SIMPLE {
        cy = cy.max(160);
    }

    let mut state = Box::new(ComboBoxState {
        hwnd: ptr::null_mut(),
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        refreshing_source: false,
        props,
        font_handle: ScopedHFont::default(),
        back_brush: ScopedHBrush::default(),
        items_archive_cache: Vec::new(),
        text_cache: Vec::new(),
        sel_text_cache: Vec::new(),
        binding: RecordBinding::default(),
        source_cache: Vec::new(),
        column_cache: Vec::new(),
    });
    state.rebuild_back_brush();

    let hwnd = ui_common::create_window_utf8(
        0,
        "ComboBox",
        &state.props.text,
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

    let base_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
    if base_h != CB_ERR {
        let h_val = 1.max((base_h as i32) + state.props.line_spacing);
        w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
    }
    w32::SendMessageW(hwnd, CB_LIMITTEXT, 0.max(state.props.max_length) as usize, 0);

    let val_count = state.props.item_values.len() / 4;
    for (i, item) in state.props.items.iter().enumerate() {
        let witem = edk::ui::to_wide_nul(item);
        let idx = w32::SendMessageW(hwnd, CB_ADDSTRING, 0, witem.as_ptr() as isize);
        if idx >= 0 && i < val_count {
            let mut bytes = [0u8; 4];
            bytes.copy_from_slice(&state.props.item_values[i * 4..i * 4 + 4]);
            let val = i32::from_le_bytes(bytes);
            w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val as isize);
        }
    }

    let last = (state.props.items.len() as i32) - 1;
    state.props.current = (-1).max(last.min(state.props.current));
    w32::SendMessageW(hwnd, CB_SETCURSEL, (state.props.current as isize) as usize, 0);

    if state.props.cb_type != 2 {
        edk::ui::win32::set_window_text_utf8(hwnd, &state.props.text);
        state.apply_selection();
    }

    state.binding = RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        KIND_TAG_COMBO_BOX,
        state,
        Some(combo_box_msg_handler),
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *mut ComboBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let hwnd = st.hwnd;
    let val = &*value;

    match index {
        0 => {
            let nt = val.int_val.clamp(0, 2);
            if nt == st.props.cb_type {
                return 0;
            }
            st.props.cb_type = nt;
            if nt == 0 && st.props.background == 0x00FF_FFFF {
                st.props.background = CLR_DEFAULT;
            } else if nt != 0 && st.props.background == CLR_DEFAULT {
                st.props.background = 0x00FF_FFFF;
            }
            return 1;
        }
        1 => {
            st.props.text = ui_common::cstr_to_string(val.text);
            if st.props.cb_type != 2 {
                let txt = st.props.text.clone();
                edk::ui::win32::set_window_text_utf8(hwnd, &txt);
            }
        }
        2 => {
            st.props.max_length = val.int_val.clamp(0, 0x7FFF);
            if st.props.cb_type != 2 {
                w32::SendMessageW(hwnd, CB_LIMITTEXT, st.props.max_length as usize, 0);
            }
        }
        3 | 4 => {
            if val.int_val == -1 {
                let wlen = if st.props.cb_type != 2 {
                    edk::ui::win32::get_window_text_utf8(hwnd)
                        .encode_utf16()
                        .count() as i32
                } else {
                    0
                };
                st.props.sel_start = if index == 3 { wlen } else { 0 };
                st.props.sel_length = if index == 4 { wlen } else { 0 };
            } else if index == 3 {
                st.props.sel_start = 0.max(val.int_val);
            } else {
                st.props.sel_length = 0.max(val.int_val);
            }
            st.apply_selection();
        }
        5 => {
            if st.props.cb_type != 2 {
                let mut s = 0u32;
                let mut e = 0u32;
                let r = w32::SendMessageW(
                    hwnd,
                    CB_GETEDITSEL,
                    (&mut s as *mut u32) as usize,
                    (&mut e as *mut u32) as isize,
                );
                if r != CB_ERR {
                    let wcur: Vec<u16> = edk::ui::win32::get_window_text_utf8(hwnd)
                        .encode_utf16()
                        .collect();
                    let start = (s as usize).min(wcur.len());
                    let end = (e as usize).min(wcur.len());
                    let rep_str = ui_common::cstr_to_string(val.text);
                    let wrep: Vec<u16> = rep_str.encode_utf16().collect();
                    let mut wnew = Vec::with_capacity(wcur.len() + wrep.len());
                    wnew.extend_from_slice(&wcur[..start]);
                    wnew.extend_from_slice(&wrep);
                    if end >= start {
                        wnew.extend_from_slice(&wcur[end..]);
                    }
                    st.props.text = edk::ui::from_wide(&wnew);
                    let new_text = st.props.text.clone();
                    edk::ui::win32::set_window_text_utf8(hwnd, &new_text);
                    let caret = (start + wrep.len()) as i32;
                    w32::SendMessageW(hwnd, CB_SETEDITSEL, 0, make_lparam(caret, caret));
                }
            }
        }
        6 => {
            let nv = if val.bool_val != 0 { 1 } else { 0 };
            if st.props.sorted == nv {
                return 0;
            }
            st.props.sorted = nv;
            return 1;
        }
        7 => {
            let cur_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
            let base = if cur_h != CB_ERR {
                (cur_h as i32) - st.props.line_spacing
            } else {
                14
            };
            st.props.line_spacing = val.int_val.clamp(0, 0x7FFF);
            let h_val = 1.max(base + st.props.line_spacing);
            w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        8 => {
            st.props.foreground = val.color;
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        9 => {
            st.props.background = val.color;
            st.rebuild_back_brush();
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        10 => {
            if !ui_common::set_blob_from_prop(&mut st.props.font, val) {
                return 0;
            }
            let cur_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
            let base = if cur_h != CB_ERR {
                (cur_h as i32) - st.props.line_spacing
            } else {
                14
            };
            w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, 1.max(base) as isize);
            st.apply_font();
            let new_h = w32::SendMessageW(hwnd, CB_GETITEMHEIGHT, 0, 0);
            if new_h != CB_ERR {
                let h_val = 1.max((new_h as i32) + st.props.line_spacing);
                w32::SendMessageW(hwnd, CB_SETITEMHEIGHT, 0, h_val as isize);
            }
            w32::InvalidateRect(hwnd, ptr::null(), 1);
        }
        11 => {
            let cnt = w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32;
            st.props.current = (-1).max(val.int_val.min(cnt - 1));
            w32::SendMessageW(hwnd, CB_SETCURSEL, (st.props.current as isize) as usize, 0);
        }
        12 => {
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
        13 => {
            if !ui_common::set_blob_from_prop(&mut st.props.item_values, val) {
                return 0;
            }
            return 1;
        }
        14 => {
            st.props.source = ui_common::cstr_to_string(val.text);
            st.binding.set_source(&st.props.source);
        }
        15 => {
            st.props.column = ui_common::cstr_to_string(val.text);
            st.binding.refresh();
        }
        16 => {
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *mut ComboBoxState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let out = &mut *out_ptr;

    match index {
        0 => out.int_val = st.props.cb_type,
        1 => {
            if !st.in_design_mode {
                st.props.text = edk::ui::win32::get_window_text_utf8(st.hwnd);
            }
            out.text = ui_common::write_cstring_cache(&mut st.text_cache, &st.props.text);
        }
        2 => out.int_val = st.props.max_length,
        3 | 4 => {
            if st.in_design_mode {
                out.int_val = if index == 3 {
                    st.props.sel_start
                } else {
                    st.props.sel_length
                };
            } else {
                let mut s = 0u32;
                let mut e = 0u32;
                let r = w32::SendMessageW(
                    st.hwnd,
                    CB_GETEDITSEL,
                    (&mut s as *mut u32) as usize,
                    (&mut e as *mut u32) as isize,
                );
                if r == CB_ERR {
                    out.int_val = 0;
                } else if index == 3 {
                    out.int_val = s as i32;
                } else {
                    out.int_val = e.saturating_sub(s) as i32;
                }
            }
        }
        5 => {
            let mut sel_text = String::new();
            let mut s = 0u32;
            let mut e = 0u32;
            let r = w32::SendMessageW(
                st.hwnd,
                CB_GETEDITSEL,
                (&mut s as *mut u32) as usize,
                (&mut e as *mut u32) as isize,
            );
            if r != CB_ERR && e > s {
                let wcur: Vec<u16> = edk::ui::win32::get_window_text_utf8(st.hwnd)
                    .encode_utf16()
                    .collect();
                let start = (s as usize).min(wcur.len());
                let end = (e as usize).min(wcur.len());
                if end > start {
                    sel_text = edk::ui::from_wide(&wcur[start..end]);
                }
            }
            out.text = ui_common::write_cstring_cache(&mut st.sel_text_cache, &sel_text);
        }
        6 => out.bool_val = if st.props.sorted != 0 { 1 } else { 0 },
        7 => out.int_val = st.props.line_spacing,
        8 => out.color = st.props.foreground,
        9 => out.color = st.props.background,
        10 => {
            out.data = UnitPropertyBinary {
                data: if st.props.font.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.font.as_mut_ptr()
                },
                data_size: st.props.font.len() as i32,
            };
        }
        11 => {
            if !st.in_design_mode {
                st.props.current = w32::SendMessageW(st.hwnd, CB_GETCURSEL, 0, 0) as i32;
            }
            out.int_val = st.props.current;
        }
        12 => return save_string_array_blob(&st.props.items, &mut st.items_archive_cache, out),
        13 => {
            out.data = UnitPropertyBinary {
                data: if st.props.item_values.is_empty() {
                    ptr::null_mut()
                } else {
                    st.props.item_values.as_mut_ptr()
                },
                data_size: st.props.item_values.len() as i32,
            };
        }
        14 => out.text = ui_common::write_cstring_cache(&mut st.source_cache, &st.props.source),
        15 => out.text = ui_common::write_cstring_cache(&mut st.column_cache, &st.props.column),
        16 => out.bool_val = if st.props.remove_duplicates != 0 { 1 } else { 0 },
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_COMBO_BOX) as *const ComboBoxState;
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
    let mut p = ComboBoxProps::default();
    if !p.load_raw(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    ui_common::apply_lang_cnv_string(&mut p.text, fn_cnv, param);
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    apply_lang_cnv_string_array(&mut p.items, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
    ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
    let mut wr = PropWriter::new();
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

// ComboBox Member Command Implementations (12 methods: slots 234..245)

pub(crate) fn cb_get_top_index(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, CB_GETTOPINDEX, 0, 0) as i32 }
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

pub(crate) fn cb_set_top_index(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe { w32::SendMessageW(hwnd, CB_SETTOPINDEX, idx as isize as usize, 0) != CB_ERR }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn cb_get_count(unit: UnitRef) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 }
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

pub(crate) fn cb_get_item_data(unit: UnitRef, idx: i32) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { w32::SendMessageW(hwnd, CB_GETITEMDATA, idx as usize, 0) as i32 };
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

pub(crate) fn cb_set_item_data(unit: UnitRef, idx: i32, data: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as isize as usize, data as isize) != CB_ERR
            }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx, data);
        false
    }
}

pub(crate) fn cb_get_item_text(unit: UnitRef, idx: i32) -> String {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() && idx >= 0 {
            let cnt = unsafe { w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32 };
            if idx < cnt {
                return unsafe { read_cb_text_utf8(hwnd, idx) };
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

pub(crate) fn cb_set_item_text(unit: UnitRef, idx: i32, text: &str) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || idx < 0 {
            return false;
        }
        unsafe {
            let cnt = w32::SendMessageW(hwnd, CB_GETCOUNT, 0, 0) as i32;
            if idx >= cnt {
                return false;
            }
            let cur_sel = w32::SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
            let str_old = read_cb_text_utf8(hwnd, idx);
            if text != str_old {
                let item_data = w32::SendMessageW(hwnd, CB_GETITEMDATA, idx as usize, 0);
                w32::SendMessageW(hwnd, CB_DELETESTRING, idx as usize, 0);
                let wnew = edk::ui::to_wide_nul(text);
                let new_idx = w32::SendMessageW(
                    hwnd,
                    CB_INSERTSTRING,
                    idx as usize,
                    wnew.as_ptr() as isize,
                );
                if new_idx >= 0 {
                    w32::SendMessageW(hwnd, CB_SETITEMDATA, new_idx as usize, item_data);
                }
                if cur_sel != CB_ERR {
                    w32::SendMessageW(hwnd, CB_SETCURSEL, cur_sel as usize, 0);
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

pub(crate) fn cb_add_string(unit: UnitRef, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx = unsafe { w32::SendMessageW(hwnd, CB_ADDSTRING, 0, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val);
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

pub(crate) fn cb_insert_string(unit: UnitRef, pos: i32, text: &str, data: Option<i32>) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() || pos < 0 {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        let idx =
            unsafe { w32::SendMessageW(hwnd, CB_INSERTSTRING, pos as usize, wtxt.as_ptr() as isize) };
        if idx >= 0 {
            let val = data.unwrap_or(0) as isize;
            unsafe {
                w32::SendMessageW(hwnd, CB_SETITEMDATA, idx as usize, val);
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

pub(crate) fn cb_delete_string(unit: UnitRef, idx: i32) -> bool {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        !hwnd.is_null()
            && unsafe { w32::SendMessageW(hwnd, CB_DELETESTRING, idx as isize as usize, 0) != CB_ERR }
    }
    #[cfg(not(windows))]
    {
        let _ = (unit, idx);
        false
    }
}

pub(crate) fn cb_clear(unit: UnitRef) {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if !hwnd.is_null() {
            unsafe {
                w32::SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
            }
        }
    }
    #[cfg(not(windows))]
    {
        let _ = unit;
    }
}

pub(crate) fn cb_sel_item(unit: UnitRef, text: &str) -> i32 {
    #[cfg(windows)]
    {
        let hwnd = resolve_unit_ref_hwnd(unit);
        if hwnd.is_null() {
            return -1;
        }
        let wtxt = edk::ui::to_wide_nul(text);
        unsafe {
            w32::SendMessageW(
                hwnd,
                CB_SELECTSTRING,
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
    eg = ComboBox,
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(13);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("组合框"),
    eg_name: edk::cstr!("ComboBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x200u32),
    unit_bmp_id: 268,
    event_count: 5,
    event_begin: EVENTS.as_ptr(),
    property_count: 25,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
