//! 数据类型 19「滑块条」 (SliderBar)
//! reflected `WM_HSCROLL`/`WM_VSCROLL` -> `Event[0] 位置被改变`),
//! exact `CPISliderBar v1` wire parity.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

const KIND_TAG_SLIDER_BAR: u32 = 0x4B00_0013;

#[cfg(windows)]
const TBS_AUTOTICKS: u32 = 0x0001;
#[cfg(windows)]
const TBS_VERT: u32 = 0x0002;
#[cfg(windows)]
const TBS_TOP: u32 = 0x0004;
#[cfg(windows)]
const TBS_BOTH: u32 = 0x0008;
#[cfg(windows)]
const TBS_NOTICKS: u32 = 0x0010;
#[cfg(windows)]
const TBS_ENABLESELRANGE: u32 = 0x0020;

#[cfg(windows)]
const TBM_GETPOS: u32 = 0x0400;
#[cfg(windows)]
const TBM_SETPOS: u32 = 0x0405;
#[cfg(windows)]
const TBM_SETRANGEMIN: u32 = 0x0407;
#[cfg(windows)]
const TBM_SETRANGEMAX: u32 = 0x0408;
#[cfg(windows)]
const TBM_SETSELSTART: u32 = 0x040B;
#[cfg(windows)]
const TBM_SETSELEND: u32 = 0x040C;
#[cfg(windows)]
const TBM_GETSELSTART: u32 = 0x0411;
#[cfg(windows)]
const TBM_GETSELEND: u32 = 0x0412;
#[cfg(windows)]
const TBM_SETTICFREQ: u32 = 0x0414;
#[cfg(windows)]
const TBM_SETPAGESIZE: u32 = 0x0415;
#[cfg(windows)]
const TBM_SETLINESIZE: u32 = 0x0417;

#[cfg(windows)]
const SB_ENDSCROLL: u16 = 8;

static PROPERTIES: [UnitProperty; 20] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("方向", "orient", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "横向\0纵向\0"),
    edk::edk_unit_prop!("刻度类型", "TickStyle", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无\0上/左\0下/右\0双向\0"),
    edk::edk_unit_prop!("单位刻度值", "TickFreq", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("允许选择", "AllowSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("首选择位置", "SelStart", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("选择长度", "SelLength", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("页改变值", "PageChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户在空隙处单击后滑块条位置的增减数值"),
    edk::edk_unit_prop!("行改变值", "LineChange", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当用户拖动滑块时滑块条位置的每次增减数值"),
    edk::edk_unit_prop!("最小位置", "MinPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最大位置", "MaxPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("位置", "pos", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设定滑块条的现行位置"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("位置被改变", ""),
];

/// Exact `CPISliderBar v1` wire layout (`krnl2.cpp:5886-5929`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct SliderBarProps {
    pub border: i32,
    pub vertical: i32,
    pub tick_type: i32,
    pub tick_freq: i32,
    pub sel_enabled: i32,
    pub sel_start: i32,
    pub sel_length: i32,
    pub page_step: i32,
    pub line_step: i32,
    pub minimum: i32,
    pub maximum: i32,
    pub position: i32,
}

impl Default for SliderBarProps {
    fn default() -> Self {
        Self {
            border: 0,
            vertical: 0,
            tick_type: 2,
            tick_freq: 1,
            sel_enabled: 0,
            sel_start: 0,
            sel_length: 0,
            page_step: 5,
            line_step: 1,
            minimum: 1,
            maximum: 10,
            position: 1,
        }
    }
}

impl SliderBarProps {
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
            self.vertical = v;
        }
        if let Some(v) = rd.read_i32() {
            self.tick_type = v;
        }
        if let Some(v) = rd.read_i32() {
            self.tick_freq = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sel_enabled = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sel_start = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sel_length = v;
        }
        if let Some(v) = rd.read_i32() {
            self.page_step = v;
        }
        if let Some(v) = rd.read_i32() {
            self.line_step = v;
        }
        if let Some(v) = rd.read_i32() {
            self.minimum = v;
        }
        if let Some(v) = rd.read_i32() {
            self.maximum = v;
        }
        if let Some(v) = rd.read_i32() {
            self.position = v;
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
        wr.write_i32(self.vertical);
        wr.write_i32(self.tick_type);
        wr.write_i32(self.tick_freq);
        wr.write_i32(self.sel_enabled);
        wr.write_i32(self.sel_start);
        wr.write_i32(self.sel_length);
        wr.write_i32(self.page_step);
        wr.write_i32(self.line_step);
        wr.write_i32(self.minimum);
        wr.write_i32(self.maximum);
        wr.write_i32(self.position);
    }
}

#[cfg(windows)]
struct SliderBarState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: SliderBarProps,
}

#[cfg(windows)]
impl SliderBarState {
    fn clamp_pos(&self, v: i32) -> i32 {
        let lo = self.props.minimum.min(self.props.maximum);
        let hi = self.props.minimum.max(self.props.maximum);
        v.clamp(lo, hi)
    }

    fn clamp_step(&self, step: i32) -> i32 {
        let dist = if self.props.maximum >= self.props.minimum {
            (self.props.maximum as i64) - (self.props.minimum as i64)
        } else {
            (self.props.minimum as i64) - (self.props.maximum as i64)
        };
        1i64.max(dist.min(step as i64)) as i32
    }

    fn clamp_sel(&self, v: i64) -> i32 {
        let lo = self.props.minimum.min(self.props.maximum) as i64;
        let hi = self.props.minimum.max(self.props.maximum) as i64;
        v.clamp(lo, hi) as i32
    }

    fn apply_range(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let lo = self.props.minimum.min(self.props.maximum);
        let hi = self.props.minimum.max(self.props.maximum);
        unsafe {
            w32::SendMessageW(self.hwnd, TBM_SETRANGEMIN, 0, lo as isize);
            w32::SendMessageW(self.hwnd, TBM_SETRANGEMAX, 1, hi as isize);
        }
    }

    fn apply_selection(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let s = self.clamp_sel(self.props.sel_start as i64);
        let e = self.clamp_sel((self.props.sel_start as i64) + (self.props.sel_length as i64));
        unsafe {
            w32::SendMessageW(self.hwnd, TBM_SETSELSTART, 0, s as isize);
            w32::SendMessageW(self.hwnd, TBM_SETSELEND, 1, e as isize);
        }
    }
}

#[cfg(windows)]
unsafe fn slider_bar_msg_handler(
    state_ptr: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    _lparam: isize,
) -> Option<isize> {
    if state_ptr.is_null() || !ui_common::is_reflected_msg(msg) {
        return None;
    }
    let orig = ui_common::unreflect_msg(msg);
    if orig != w32::WM_HSCROLL && orig != w32::WM_VSCROLL {
        return None;
    }
    let scroll_code = edk::ui::win32::loword(wparam);
    if scroll_code == SB_ENDSCROLL {
        return Some(0);
    }
    let st_raw = state_ptr as *mut SliderBarState;
    let pos = w32::SendMessageW(hwnd, TBM_GETPOS, 0, 0) as i32;
    let (in_design, form_id, unit_id) = {
        let s = &mut *st_raw;
        s.props.position = pos;
        (s.in_design_mode, s.form_id, s.unit_id)
    };
    if !in_design {
        let _ = ui_common::fire_unit_event_full(form_id, unit_id, 0, &[]);
    }
    Some(0)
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
    let mut props = SliderBarProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    ui_common::ensure_common_controls();

    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | TBS_AUTOTICKS;
    if props.vertical != 0 {
        style |= TBS_VERT;
    }
    match props.tick_type {
        0 => style |= TBS_NOTICKS,
        1 => style |= TBS_TOP,
        3 => style |= TBS_BOTH,
        _ => {}
    }
    if props.sel_enabled != 0 {
        style |= TBS_ENABLESELRANGE;
    }

    let hwnd = ui_common::create_window_utf8(
        0,
        "msctls_trackbar32",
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

    let state = Box::new(SliderBarState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design_mode != 0,
        props,
    });
    state.apply_range();
    let pos = state.clamp_pos(state.props.position);
    let line_step = state.clamp_step(state.props.line_step);
    let page_step = state.clamp_step(state.props.page_step);
    let tick_freq = state.clamp_step(state.props.tick_freq);
    w32::SendMessageW(hwnd, TBM_SETPOS, 1, pos as isize);
    w32::SendMessageW(hwnd, TBM_SETLINESIZE, 0, line_step as isize);
    w32::SendMessageW(hwnd, TBM_SETPAGESIZE, 0, page_step as isize);
    w32::SendMessageW(hwnd, TBM_SETTICFREQ, tick_freq as usize, 0);
    if state.props.sel_enabled != 0 {
        state.apply_selection();
    }
    ui_common::apply_control_border(hwnd, state.props.border);

    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        KIND_TAG_SLIDER_BAR,
        state,
        Some(slider_bar_msg_handler),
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_SLIDER_BAR) as *mut SliderBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let val = &*value;
    let qty = val.int_val.clamp(0, 0x7FFF);

    match index {
        0 => {
            st.props.border = qty.min(5);
            ui_common::apply_control_border(st.hwnd, st.props.border);
        }
        1 => {
            let next = qty.min(1);
            let changed = st.props.vertical != next;
            st.props.vertical = next;
            return if changed { 1 } else { 0 };
        }
        2 => {
            let next = qty.min(3);
            let changed = st.props.tick_type != next;
            st.props.tick_type = next;
            return if changed { 1 } else { 0 };
        }
        3 => {
            st.props.tick_freq = qty;
            let tf = st.clamp_step(st.props.tick_freq);
            w32::SendMessageW(st.hwnd, TBM_SETTICFREQ, tf as usize, 0);
        }
        4 => {
            let next = if val.bool_val != 0 { 1 } else { 0 };
            let changed = st.props.sel_enabled != next;
            st.props.sel_enabled = next;
            return if changed { 1 } else { 0 };
        }
        5 => {
            st.props.sel_start = qty;
            if st.props.sel_enabled != 0 {
                st.apply_selection();
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
        }
        6 => {
            st.props.sel_length = qty;
            if st.props.sel_enabled != 0 {
                st.apply_selection();
                w32::InvalidateRect(st.hwnd, ptr::null(), 1);
            }
        }
        7 => {
            st.props.page_step = 1.max(qty);
            let ps = st.clamp_step(st.props.page_step);
            w32::SendMessageW(st.hwnd, TBM_SETPAGESIZE, 0, ps as isize);
        }
        8 => {
            st.props.line_step = 1.max(qty);
            let ls = st.clamp_step(st.props.line_step);
            w32::SendMessageW(st.hwnd, TBM_SETLINESIZE, 0, ls as isize);
        }
        9 => {
            st.props.minimum = qty;
            st.apply_range();
        }
        10 => {
            st.props.maximum = qty;
            st.apply_range();
        }
        11 => {
            st.props.position = qty;
            let pos = st.clamp_pos(st.props.position);
            w32::SendMessageW(st.hwnd, TBM_SETPOS, 1, pos as isize);
        }
        _ => {}
    }
    0
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data(
    hunit: HUnit,
    index: i32,
    value: *mut UnitPropertyValue,
) -> Bool {
    if value.is_null() {
        return 0;
    }
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_SLIDER_BAR) as *const SliderBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &*state_ptr;
    let p = &st.props;
    let out = &mut *value;

    match index {
        0 => out.int_val = p.border,
        1 => out.int_val = p.vertical,
        2 => out.int_val = p.tick_type,
        3 => out.int_val = p.tick_freq,
        4 => out.bool_val = p.sel_enabled,
        5 | 6 => {
            if st.in_design_mode || st.hwnd.is_null() || w32::IsWindow(st.hwnd) == 0 {
                out.int_val = if index == 5 { p.sel_start } else { p.sel_length };
            } else {
                let start = w32::SendMessageW(st.hwnd, TBM_GETSELSTART, 0, 0) as i32;
                let end = w32::SendMessageW(st.hwnd, TBM_GETSELEND, 0, 0) as i32;
                out.int_val = if index == 5 { start } else { end - start };
            }
        }
        7 => out.int_val = p.page_step,
        8 => out.int_val = p.line_step,
        9 => out.int_val = p.minimum,
        10 => out.int_val = p.maximum,
        11 => out.int_val = p.position,
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_SLIDER_BAR) as *const SliderBarState;
    if state_ptr.is_null() {
        return ptr::null_mut();
    }
    let mut wr = PropWriter::new();
    (*state_ptr).props.save(&mut wr);
    wr.to_hglobal(None)
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = SliderBar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(19);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("滑块条"),
    eg_name: edk::cstr!("SliderBar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1132,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 20,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
