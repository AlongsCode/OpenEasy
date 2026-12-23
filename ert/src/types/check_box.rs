//! 数据类型 11「选择框」 (CheckBox)，与单选框共用切换按钮实现。

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::image::{self, ImageFormat};
use crate::runtime::ui_common::{self, PropReader, PropWriter, CLR_DEFAULT};
#[cfg(windows)]
use crate::runtime::ui_common::{ScopedHBitmap, ScopedHBrush, ScopedHFont, ScopedHIcon, w32};
use crate::runtime::ui_host;
#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

const KIND_TAG_CHECK_BOX: u32 = 0x4B00_000B;
const KIND_TAG_RADIO_BOX: u32 = 0x4B00_000C;

#[cfg(windows)]
const BS_AUTOCHECKBOX: u32 = 0x0003;
#[cfg(windows)]
const BS_AUTORADIOBUTTON: u32 = 0x0009;
#[cfg(windows)]
const BS_LEFTTEXT: u32 = 0x0020;
#[cfg(windows)]
const BS_PUSHLIKE: u32 = 0x1000;
#[cfg(windows)]
const BS_FLAT: u32 = 0x8000;
#[cfg(windows)]
const BM_GETCHECK: u32 = 0x00F0;
#[cfg(windows)]
const BM_SETCHECK: u32 = 0x00F1;
#[cfg(windows)]
const BST_UNCHECKED: usize = 0;
#[cfg(windows)]
const BST_CHECKED: usize = 1;

static PROPERTIES: [UnitProperty; 21] = edk::edk_host_public_props![
    edk::edk_unit_prop!("图片", "pic", PropertyKind::PIC, PropertyState::OS_WINDOWS, "本属性指定显示在选择框上的图片"),
    edk::edk_unit_prop!("按钮形式", "PushLike", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("平面", "flat", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("标题", "caption", PropertyKind::TEXT, PropertyState::OS_WINDOWS, "标题只有在图片为空时才有效，如果希望某一字符成为此选择框的访问键，可以在该字符前面加上一个 & 字符"),
    edk::edk_unit_prop!("标题居左", "LeftCaption", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("横向对齐方式", "HorzAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "左边\0居中\0右边\0"),
    edk::edk_unit_prop!("纵向对齐方式", "VertAlign", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "顶边\0居中\0底边\0"),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("选中", "Checked", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("被单击", "当单击选择框后即产生此事件"),
];

/// 原版 `CPICheckBox v2` / `CPIRadio v1` 存档布局。
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ToggleProps {
    pub button_form: i32,
    pub flat: i32,
    pub left_text: i32,
    pub horizontal: i32,
    pub vertical: i32,
    pub foreground: u32,
    pub background: u32,
    pub selected: i32,
    pub picture: Vec<u8>,
    pub font: Vec<u8>,
    pub caption: String,
    pub source: String,
    pub column: String,
}

impl ToggleProps {
    fn new(is_radio: bool) -> Self {
        Self {
            button_form: 0,
            flat: 0,
            left_text: 0,
            horizontal: 0,
            vertical: 1,
            foreground: 0,
            background: CLR_DEFAULT,
            selected: 0,
            picture: Vec::new(),
            font: Vec::new(),
            caption: if is_radio { "单选框" } else { "选择框" }.to_owned(),
            source: String::new(),
            column: String::new(),
        }
    }

    pub(crate) unsafe fn load_raw(&mut self, data: *const u8, size: i32, is_radio: bool) -> bool {
        *self = Self::new(is_radio);
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = PropReader::from_raw(data, size);
        let max_ver = if is_radio { 1 } else { 2 };
        let Some(version) = rd.read_u32().filter(|&v| v <= max_ver) else {
            *self = Self::new(is_radio);
            return false;
        };
        if let Some(v) = rd.read_i32() { self.button_form = v; }
        if let Some(v) = rd.read_i32() { self.flat = v; }
        if let Some(v) = rd.read_i32() { self.left_text = v; }
        if let Some(v) = rd.read_i32() { self.horizontal = v; }
        if let Some(v) = rd.read_i32() { self.vertical = v; }
        if let Some(v) = rd.read_u32() { self.foreground = v; }
        if let Some(v) = rd.read_u32() { self.background = v; }
        if let Some(v) = rd.read_i32() { self.selected = v; }
        if let Some(v) = rd.read_blob() { self.picture = v; }
        if let Some(v) = rd.read_blob() { self.font = v; }
        if let Some(v) = rd.read_string(false) { self.caption = v; }
        if !is_radio && version == 2 {
            if let Some(v) = rd.read_string(false) { self.source = v; }
            if let Some(v) = rd.read_string(false) { self.column = v; }
        }
        if !rd.is_ok() {
            *self = Self::new(is_radio);
            return false;
        }
        true
    }

    pub(crate) fn save(&self, wr: &mut PropWriter, is_radio: bool) {
        wr.write_u32(if is_radio { 1 } else { 2 });
        wr.write_i32(self.button_form);
        wr.write_i32(self.flat);
        wr.write_i32(self.left_text);
        wr.write_i32(self.horizontal);
        wr.write_i32(self.vertical);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_i32(self.selected);
        wr.write_blob(&self.picture);
        wr.write_blob(&self.font);
        wr.write_string(&self.caption);
        if !is_radio {
            wr.write_string(&self.source);
            wr.write_string(&self.column);
        }
    }
}

#[cfg(windows)]
#[inline]
fn horz_btn_style(h: i32) -> u32 {
    match h { 1 => w32::BS_CENTER, 2 => w32::BS_RIGHT, _ => w32::BS_LEFT }
}

#[cfg(windows)]
#[inline]
fn vert_btn_style(v: i32) -> u32 {
    match v { 0 => w32::BS_TOP, 2 => w32::BS_BOTTOM, _ => w32::BS_VCENTER }
}

#[cfg(windows)]
struct ToggleState {
    is_radio: bool,
    changing_focus: bool,
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: ToggleProps,
    caption_cache: Vec<u8>,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
    font_handle: ScopedHFont,
    bg_brush: ScopedHBrush,
    bitmap_handle: ScopedHBitmap,
    icon_handle: ScopedHIcon,
}

#[cfg(windows)]
impl ToggleState {
    fn rebuild_bg_brush(&mut self) {
        let clr = ui_common::resolve_back_color(self.props.background);
        self.bg_brush.reset(unsafe { w32::CreateSolidBrush(clr) });
    }

    fn apply_font(&mut self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        unsafe {
            let def_font = w32::GetStockObject(w32::DEFAULT_GUI_FONT);
            w32::SendMessageW(self.hwnd, w32::WM_SETFONT, def_font as usize, 0);
        }
        self.font_handle.reset(ui_common::create_font_from_bytes(&self.props.font));
        if self.font_handle.is_valid() {
            unsafe { w32::SendMessageW(self.hwnd, w32::WM_SETFONT, self.font_handle.get() as usize, 1); }
        }
        unsafe { w32::InvalidateRect(self.hwnd, ptr::null(), 1); }
    }

    fn prepare_image_style(&mut self) -> u32 {
        self.bitmap_handle.reset(ptr::null_mut());
        self.icon_handle.reset(ptr::null_mut());
        if self.props.picture.is_empty() {
            return 0;
        }
        let fmt = image::sniff_format(&self.props.picture);
        if matches!(fmt, ImageFormat::Ico | ImageFormat::Cur) {
            let hi = ui_common::create_hicon_from_bytes(&self.props.picture, 0);
            if !hi.is_null() {
                self.icon_handle.reset(hi);
                return w32::BS_ICON;
            }
        }
        if let Some(img) = image::decode(&self.props.picture, 0) {
            if !img.is_empty() {
                let bg = ui_common::resolve_back_color(self.props.background);
                let hb = ui_common::create_hbitmap_flattened(&img, bg);
                if !hb.is_null() {
                    self.bitmap_handle.reset(hb);
                    return w32::BS_BITMAP;
                }
            }
        }
        0
    }
}

#[cfg(windows)]
unsafe fn toggle_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() {
        return None;
    }
    let st_raw = state_ptr as *mut ToggleState;
    let is_radio = (*st_raw).is_radio;

    if !is_radio && msg == data_src::WM_BOUND_RECORD_CHANGED {
        if let Some(text) = (*st_raw).binding.text(&(*st_raw).props.column) {
            let selected = data_src::str_to_bool(&text);
            (*st_raw).props.selected = i32::from(selected);
            w32::SendMessageW(hwnd, BM_SETCHECK, if selected { BST_CHECKED } else { BST_UNCHECKED }, 0);
        }
        return Some(0);
    }
    if ui_common::is_reflected_msg(msg) {
        let orig = ui_common::unreflect_msg(msg);
        if orig == w32::WM_COMMAND {
            if edk::ui::win32::hiword(wparam) == w32::BN_CLICKED {
                let (in_design, form_id, unit_id, changing) = {
                    let s = &*st_raw;
                    (s.in_design_mode, s.form_id, s.unit_id, s.changing_focus)
                };
                if !in_design {
                    let checked = i32::from(w32::SendMessageW(hwnd, BM_GETCHECK, 0, 0) as usize == BST_CHECKED);
                    (*st_raw).props.selected = checked;
                    if !is_radio || !changing {
                        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
                    }
                    return Some(0);
                }
            }
            return None;
        }
        if matches!(orig, w32::WM_CTLCOLORBTN | w32::WM_CTLCOLORSTATIC | w32::WM_CTLCOLORDLG) {
            let hdc = wparam as Handle;
            let (fg, bg, brush) = {
                let s = &*st_raw;
                (s.props.foreground & 0x00FF_FFFF, ui_common::resolve_back_color(s.props.background), s.bg_brush.get())
            };
            if !hdc.is_null() {
                w32::SetTextColor(hdc, fg);
                w32::SetBkColor(hdc, bg);
            }
            return if !brush.is_null() { Some(brush as isize) } else { None };
        }
        return None;
    }

    if is_radio && (msg == w32::WM_SETFOCUS || msg == w32::WM_KILLFOCUS) {
        let (in_design, form_id, unit_id) = {
            let s = &*st_raw;
            (s.in_design_mode, s.form_id, s.unit_id)
        };
        if !in_design {
            (*st_raw).changing_focus = true;
            let lr = w32::DefSubclassProc(hwnd, msg, wparam, lparam);
            if w32::IsWindow(hwnd) != 0 {
                (*st_raw).changing_focus = false;
                if form_id != 0 {
                    let ev = if msg == w32::WM_SETFOCUS { -7 } else { -8 };
                    let _ = ui_common::fire_unit_event_full(form_id, unit_id, ev, &[]);
                }
            }
            return Some(lr);
        }
    }
    if !is_radio && (msg == 0x806F || msg == 0x8070) {
        return Some(0);
    }
    None
}

#[cfg(windows)]
const fn toggle_tag(is_radio: bool) -> u32 {
    if is_radio { KIND_TAG_RADIO_BOX } else { KIND_TAG_CHECK_BOX }
}

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
pub(crate) unsafe extern "system" fn create_toggle_unit<const IS_RADIO: bool>(
    all_data: *mut Byte, all_data_size: i32, dw_style: Dword, parent_wnd: Handle,
    id: u32, _menu: Handle, x: i32, y: i32, cx: i32, cy: i32,
    win_form_id: Dword, unit_id: Dword, _design_wnd: Handle, in_design_mode: Bool,
) -> HUnit {
    let mut props = ToggleProps::new(IS_RADIO);
    if !props.load_raw(all_data, all_data_size, IS_RADIO) {
        return 0;
    }
    let mut state = Box::new(ToggleState {
        is_radio: IS_RADIO,
        changing_focus: false,
        binding: RecordBinding::default(),
        hwnd: ptr::null_mut(),
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        props,
        caption_cache: Vec::new(),
        source_cache: Vec::new(),
        column_cache: Vec::new(),
        font_handle: ScopedHFont::default(),
        bg_brush: ScopedHBrush::default(),
        bitmap_handle: ScopedHBitmap::default(),
        icon_handle: ScopedHIcon::default(),
    });
    state.rebuild_bg_brush();

    let img_style = state.prepare_image_style();
    let mut style = dw_style
        | w32::WS_CHILD
        | w32::WS_CLIPSIBLINGS
        | if IS_RADIO { BS_AUTORADIOBUTTON } else { BS_AUTOCHECKBOX }
        | w32::BS_MULTILINE
        | horz_btn_style(state.props.horizontal)
        | vert_btn_style(state.props.vertical)
        | img_style;
    if state.props.button_form != 0 { style |= BS_PUSHLIKE; }
    if state.props.flat != 0 { style |= BS_FLAT; }
    if state.props.left_text != 0 { style |= BS_LEFTTEXT; }

    let hwnd = ui_common::create_window_utf8(
        0, "Button", &state.props.caption, style, x, y, cx, cy, parent_wnd, id as usize as Handle,
    );
    if hwnd.is_null() {
        return 0;
    }
    state.hwnd = hwnd;
    state.apply_font();

    if state.icon_handle.is_valid() {
        w32::SendMessageW(hwnd, w32::BM_SETIMAGE, w32::IMAGE_ICON as usize, state.icon_handle.get() as isize);
    } else if state.bitmap_handle.is_valid() {
        w32::SendMessageW(hwnd, w32::BM_SETIMAGE, w32::IMAGE_BITMAP as usize, state.bitmap_handle.get() as isize);
    }
    w32::SendMessageW(hwnd, BM_SETCHECK, if state.props.selected != 0 { BST_CHECKED } else { BST_UNCHECKED }, 0);

    if !IS_RADIO {
        state.binding = RecordBinding::new(hwnd, win_form_id, in_design_mode != 0, &state.props.source);
    }
    ui_host::register_native_unit(
        hwnd, parent_wnd, win_form_id, unit_id, in_design_mode != 0,
        toggle_tag(IS_RADIO), state, Some(toggle_msg_handler), None, None,
    )
}

#[cfg(windows)]
pub(crate) unsafe extern "system" fn notify_toggle_changed<const IS_RADIO: bool>(
    hunit: HUnit, index: i32, value: *mut UnitPropertyValue, tip: *mut *mut c_char,
) -> Bool {
    if !tip.is_null() { *tip = ptr::null_mut(); }
    if value.is_null() { return 0; }
    let state_ptr = ui_host::find_unit_state_ptr(hunit, toggle_tag(IS_RADIO)) as *mut ToggleState;
    if state_ptr.is_null() { return 0; }
    let st = &mut *state_ptr;
    let hwnd = st.hwnd;
    let val = &*value;
    let frame_flags = w32::SWP_FRAMECHANGED | w32::SWP_DRAWFRAME;

    match index {
        0 => return i32::from(ui_common::set_blob_from_prop(&mut st.props.picture, val)),
        1 => {
            st.props.button_form = i32::from(val.bool_val != 0);
            ui_common::modify_style(hwnd, BS_PUSHLIKE, if st.props.button_form != 0 { BS_PUSHLIKE } else { 0 }, frame_flags);
        }
        2 => {
            st.props.flat = i32::from(val.bool_val != 0);
            ui_common::modify_style(hwnd, BS_FLAT, if st.props.flat != 0 { BS_FLAT } else { 0 }, frame_flags);
        }
        3 => {
            st.props.caption = ui_common::cstr_to_string(val.text);
            let text = st.props.caption.clone();
            edk::ui::win32::set_window_text_utf8(hwnd, &text);
            return 0;
        }
        4 => {
            st.props.left_text = i32::from(val.bool_val != 0);
            ui_common::modify_style(hwnd, BS_LEFTTEXT, if st.props.left_text != 0 { BS_LEFTTEXT } else { 0 }, frame_flags);
        }
        5 => {
            st.props.horizontal = val.int_val.clamp(0, 2);
            ui_common::modify_style(hwnd, w32::BS_CENTER, horz_btn_style(st.props.horizontal), frame_flags);
        }
        6 => {
            st.props.vertical = val.int_val.clamp(0, 2);
            ui_common::modify_style(hwnd, w32::BS_VCENTER, vert_btn_style(st.props.vertical), frame_flags);
        }
        7 => st.props.foreground = val.color,
        8 => {
            st.props.background = val.color;
            st.rebuild_bg_brush();
        }
        9 => {
            if ui_common::set_blob_from_prop(&mut st.props.font, val) {
                st.apply_font();
            }
            return 0;
        }
        10 => {
            st.props.selected = i32::from(val.bool_val != 0);
            w32::SendMessageW(hwnd, BM_SETCHECK, if st.props.selected != 0 { BST_CHECKED } else { BST_UNCHECKED }, 0);
            return 0;
        }
        11 if !IS_RADIO => {
            st.props.source = ui_common::cstr_to_string(val.text);
            st.binding.set_source(&st.props.source);
            return 0;
        }
        12 if !IS_RADIO => {
            st.props.column = ui_common::cstr_to_string(val.text);
            st.binding.refresh();
            return 0;
        }
        _ => return 0,
    }
    w32::InvalidateRect(hwnd, ptr::null(), 1);
    0
}

#[cfg(windows)]
pub(crate) unsafe extern "system" fn get_toggle_property_data<const IS_RADIO: bool>(
    hunit: HUnit, index: i32, value: *mut UnitPropertyValue,
) -> Bool {
    if value.is_null() { return 0; }
    let state_ptr = ui_host::find_unit_state_ptr(hunit, toggle_tag(IS_RADIO)) as *mut ToggleState;
    if state_ptr.is_null() { return 0; }
    let st = &mut *state_ptr;
    let out = &mut *value;

    match index {
        0 => out.data = UnitPropertyBinary {
            data: if st.props.picture.is_empty() { ptr::null_mut() } else { st.props.picture.as_mut_ptr() },
            data_size: st.props.picture.len() as i32,
        },
        1 => out.bool_val = st.props.button_form,
        2 => out.bool_val = st.props.flat,
        3 => out.text = ui_common::write_cstring_cache(&mut st.caption_cache, &st.props.caption),
        4 => out.bool_val = st.props.left_text,
        5 => out.int_val = st.props.horizontal,
        6 => out.int_val = st.props.vertical,
        7 => out.color = st.props.foreground,
        8 => out.color = st.props.background,
        9 => out.data = UnitPropertyBinary {
            data: if st.props.font.is_empty() { ptr::null_mut() } else { st.props.font.as_mut_ptr() },
            data_size: st.props.font.len() as i32,
        },
        10 => {
            if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
                st.props.selected = i32::from(w32::SendMessageW(st.hwnd, BM_GETCHECK, 0, 0) as usize == BST_CHECKED);
            }
            out.bool_val = st.props.selected;
        }
        11 if !IS_RADIO => out.text = ui_common::write_cstring_cache(&mut st.source_cache, &st.props.source),
        12 if !IS_RADIO => out.text = ui_common::write_cstring_cache(&mut st.column_cache, &st.props.column),
        _ => return 0,
    }
    1
}

#[cfg(windows)]
pub(crate) unsafe extern "system" fn get_all_toggle_property_data<const IS_RADIO: bool>(hunit: HUnit) -> Handle {
    let state_ptr = ui_host::find_unit_state_ptr(hunit, toggle_tag(IS_RADIO)) as *mut ToggleState;
    if state_ptr.is_null() { return ptr::null_mut(); }
    let st = &mut *state_ptr;
    if !st.hwnd.is_null() && w32::IsWindow(st.hwnd) != 0 {
        st.props.selected = i32::from(w32::SendMessageW(st.hwnd, BM_GETCHECK, 0, 0) as usize == BST_CHECKED);
    }
    let mut wr = PropWriter::new();
    st.props.save(&mut wr, IS_RADIO);
    wr.to_hglobal(None)
}

#[cfg(windows)]
pub(crate) unsafe extern "system" fn lang_cnv_toggle<const IS_RADIO: bool>(
    all_data: *mut Byte, all_data_size: *mut i32, fn_cnv: Option<PfnCnv>, param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() { return ptr::null_mut(); }
    let mut p = ToggleProps::new(IS_RADIO);
    if !p.load_raw(all_data, *all_data_size, IS_RADIO) { return ptr::null_mut(); }
    ui_common::apply_lang_cnv_string(&mut p.caption, fn_cnv, param);
    ui_common::apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    if !IS_RADIO {
        ui_common::apply_lang_cnv_string(&mut p.source, fn_cnv, param);
        ui_common::apply_lang_cnv_string(&mut p.column, fn_cnv, param);
    }
    let mut wr = PropWriter::new();
    p.save(&mut wr, IS_RADIO);
    wr.to_hglobal(Some(&mut *all_data_size))
}

#[cfg(windows)]
pub(crate) unsafe fn dispatch_toggle_interface<const IS_RADIO: bool>(id: InterfaceId) -> Option<PfnInterface> {
    match id {
        InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_toggle_unit::<IS_RADIO>)),
        InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_toggle_changed::<IS_RADIO>)),
        InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_toggle_property_data::<IS_RADIO>)),
        InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_toggle_property_data::<IS_RADIO>)),
        InterfaceId::LANG_CNV => Some(core::mem::transmute::<PfnLangCnv, PfnInterface>(lang_cnv_toggle::<IS_RADIO>)),
        _ => None,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = CheckBox,
    |id| {
        #[cfg(windows)]
        { dispatch_toggle_interface::<false>(id) }
        #[cfg(not(windows))]
        { let _ = id; None }
    }
}

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(11);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("选择框"),
    eg_name: edk::cstr!("CheckBox"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw() | 0x1000u32),
    unit_bmp_id: 266,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 21,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
