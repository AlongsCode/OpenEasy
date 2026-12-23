//! 数据类型 18「进度条」 (ProcessBar)
//! `PBM_SETRANGE32`, `PBM_SETPOS`), exact `CPIProcessBar v1` wire parity.

use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};
use crate::runtime::ui_host;

#[cfg(windows)]
use crate::runtime::ui_common::w32;

const KIND_TAG_PROCESS_BAR: u32 = 0x4B00_0012;

#[cfg(windows)]
const PBS_SMOOTH: u32 = 0x01;
#[cfg(windows)]
const PBS_VERTICAL: u32 = 0x04;
#[cfg(windows)]
const PBM_SETPOS: u32 = 0x0402;
#[cfg(windows)]
const PBM_SETRANGE32: u32 = 0x0406;

static PROPERTIES: [UnitProperty; 14] = edk::edk_host_public_props![
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("方向", "orient", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "横向\0纵向\0"),
    edk::edk_unit_prop!("显示方式", "DrawMode", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "分块\0连续\0"),
    edk::edk_unit_prop!("最小位置", "MinPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最大位置", "MaxPos", PropertyKind::INT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("位置", "pos", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性设定进度条的现行位置"),
];

/// Exact `CPIProcessBar v1` wire layout (`krnl2.cpp:4914-4952`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ProcessBarProps {
    pub border: i32,
    pub vertical: i32,
    pub smooth: i32,
    pub minimum: i32,
    pub maximum: i32,
    pub position: i32,
}

impl Default for ProcessBarProps {
    fn default() -> Self {
        Self {
            border: 3,
            vertical: 0,
            smooth: 0,
            minimum: 0,
            maximum: 100,
            position: 0,
        }
    }
}

impl ProcessBarProps {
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
            self.smooth = v;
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
        wr.write_i32(self.smooth);
        wr.write_i32(self.minimum);
        wr.write_i32(self.maximum);
        wr.write_i32(self.position);
    }
}

#[cfg(windows)]
struct ProcessBarState {
    hwnd: Handle,
    props: ProcessBarProps,
}

#[cfg(windows)]
impl ProcessBarState {
    fn apply_range(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let lo = self.props.minimum.min(self.props.maximum);
        let hi = self.props.minimum.max(self.props.maximum);
        unsafe {
            w32::SendMessageW(self.hwnd, PBM_SETRANGE32, lo as usize, hi as isize);
        }
    }

    fn apply_position(&self) {
        if self.hwnd.is_null() || unsafe { w32::IsWindow(self.hwnd) } == 0 {
            return;
        }
        let lo = self.props.minimum.min(self.props.maximum);
        let hi = self.props.minimum.max(self.props.maximum);
        let pos = self.props.position.clamp(lo, hi);
        unsafe {
            w32::SendMessageW(self.hwnd, PBM_SETPOS, pos as usize, 0);
        }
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
    let mut props = ProcessBarProps::default();
    if !props.load_raw(all_data, all_data_size) {
        return 0;
    }
    ui_common::ensure_common_controls();

    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    if props.vertical != 0 {
        style |= PBS_VERTICAL;
    }
    if props.smooth != 0 {
        style |= PBS_SMOOTH;
    }

    let hwnd = ui_common::create_window_utf8(
        0,
        "msctls_progress32",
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

    let border = props.border;
    let state = Box::new(ProcessBarState { hwnd, props });
    state.apply_range();
    state.apply_position();
    ui_common::apply_control_border(hwnd, border);

    ui_host::register_native_unit(
        hwnd,
        parent_wnd,
        win_form_id,
        unit_id,
        in_design_mode != 0,
        KIND_TAG_PROCESS_BAR,
        state,
        None,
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
    let state_ptr = ui_host::find_unit_state_ptr(hunit, KIND_TAG_PROCESS_BAR) as *mut ProcessBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let st = &mut *state_ptr;
    let val = &*value;

    match index {
        0 => {
            st.props.border = val.int_val.clamp(0, 5);
            ui_common::apply_control_border(st.hwnd, st.props.border);
        }
        1 => {
            let next = val.int_val.clamp(0, 1);
            let changed = st.props.vertical != next;
            st.props.vertical = next;
            return if changed { 1 } else { 0 };
        }
        2 => {
            let next = val.int_val.clamp(0, 1);
            let changed = st.props.smooth != next;
            st.props.smooth = next;
            return if changed { 1 } else { 0 };
        }
        3 => {
            st.props.minimum = val.int_val.clamp(0, 0x7FFF);
            st.apply_range();
        }
        4 => {
            st.props.maximum = val.int_val.clamp(0, 0x7FFF);
            st.apply_range();
        }
        5 => {
            st.props.position = val.int_val.clamp(0, 0x7FFF);
            st.apply_position();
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
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_PROCESS_BAR) as *const ProcessBarState;
    if state_ptr.is_null() {
        return 0;
    }
    let p = &(*state_ptr).props;
    let out = &mut *value;

    match index {
        0 => out.int_val = p.border,
        1 => out.int_val = p.vertical,
        2 => out.int_val = p.smooth,
        3 => out.int_val = p.minimum,
        4 => out.int_val = p.maximum,
        5 => out.int_val = p.position,
        _ => return 0,
    }
    1
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data(hunit: HUnit) -> Handle {
    let state_ptr =
        ui_host::find_unit_state_ptr(hunit, KIND_TAG_PROCESS_BAR) as *const ProcessBarState;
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
    eg = ProcessBar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
                InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
                InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
                InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(18);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("进度条"),
    eg_name: edk::cstr!("ProcessBar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw() | 0x4000000u32),
    unit_bmp_id: 1133,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 14,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
