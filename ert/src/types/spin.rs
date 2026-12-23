//! 数据类型 29「调节器」 (Spin) — Pure-Win32 `msctls_updown32`

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::ui_common::{
    create_window_utf8, ensure_common_controls, fire_unit_event_full, mark_reflected_handled,
    reflect_msg, w32, PropReader, PropWriter,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 10] = edk::edk_host_public_props![
    edk::edk_unit_prop!("方向", "orient", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "横向\0纵向\0"),
    edk::edk_unit_prop!("热点跟踪", "HotTrack", PropertyKind::BOOL, PropertyState::OS_WINDOWS, "指定当鼠标移动到组件上时是否显示热点状态"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("调节钮被按下", "", EventState(EventState::OS_WINDOWS.raw() | EventState::VERSION2.raw()), [
        edk::edk_event_arg2!("按钮值", "如果按下的是调节器的向上箭头按钮，参数值为 1，否则为 -1", EventArgState::NONE, SDT_INT),
    ], SDT_NULL),
];

/// Component kind tag for `调节器` (type_id = 29).
#[cfg(windows)]
pub(crate) const SPIN_KIND_TAG: u32 = 0x4B00_001D;

#[cfg(windows)]
const UDS_HOTTRACK: u32 = 0x0100;

// 1. Exact `CPISpin` v1 Binary Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq, Eq)]
struct SpinProps {
    direction: i32, // 0=横向 (UDS_HORZ), 1=纵向
    hot_track: i32, // 0/1 (UDS_HOTTRACK)
}

#[cfg(windows)]
impl Default for SpinProps {
    fn default() -> Self {
        Self {
            direction: 1,
            hot_track: 0,
        }
    }
}

#[cfg(windows)]
impl SpinProps {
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
        if let Some(v) = rd.read_i32() {
            self.direction = v;
        }
        if let Some(v) = rd.read_i32() {
            self.hot_track = v;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.direction);
        wr.write_i32(self.hot_track);
    }
}

// 2. `SpinState` & Reflected `UDN_DELTAPOS` Handler

#[cfg(windows)]
struct SpinState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: SpinProps,
}

#[cfg(windows)]
unsafe fn spin_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    _wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    if msg == reflect_msg(w32::WM_NOTIFY) {
        if lparam == 0 {
            return None;
        }
        let nm = &*(lparam as *const w32::NMHDR);
        if nm.code == w32::UDN_DELTAPOS {
            mark_reflected_handled(hwnd, msg);
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const SpinState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let ud = &*(lparam as *const w32::NMUPDOWN);
                let btn_val = if ud.iDelta >= 0 { -1 } else { 1 };
                let _ = fire_unit_event_full(form_id, unit_id, 0, &[btn_val]); // 调节钮被按下
            }
            return Some(0);
        }
        return None;
    }

    if msg == 0x806F || msg == 0x8076 {
        return Some(0);
    }
    None
}

#[cfg(windows)]
unsafe fn spin_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut SpinState);
        st.hwnd = ptr::null_mut();
    }
}

// 3. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_spin(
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
    let mut props = SpinProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }
    ensure_common_controls();

    let in_design = bl_in_design_mode != 0;
    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    if props.direction == 0 {
        style |= w32::UDS_HORZ;
    }
    if props.hot_track != 0 {
        style |= UDS_HOTTRACK;
    }

    let hwnd = create_window_utf8(
        0,
        "msctls_updown32",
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
    w32::MoveWindow(hwnd, x, y, cx, cy, 0);

    let state = Box::new(SpinState {
        hwnd,
        form_id: win_form_id,
        unit_id,
        in_design_mode: in_design,
        props,
    });

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        SPIN_KIND_TAG,
        state,
        Some(spin_msg_handler),
        None,
        Some(spin_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_spin(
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
    ui_host::with_unit_state::<SpinState, Bool>(h_unit, SPIN_KIND_TAG, |st| {
        if index == 0 {
            let next = val.int_val.clamp(0, 1);
            if st.props.direction == next {
                return 0;
            }
            st.props.direction = next;
            return 1;
        }
        if index == 1 {
            let next = if val.bool_val != 0 { 1 } else { 0 };
            if st.props.hot_track == next {
                return 0;
            }
            st.props.hot_track = next;
            return 1;
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_spin(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<SpinState, Bool>(h_unit, SPIN_KIND_TAG, |st| {
        match index {
            0 => out_ref.int_val = st.props.direction,
            1 => out_ref.bool_val = st.props.hot_track,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_spin(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<SpinState, Handle>(h_unit, SPIN_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(12);
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = Spin,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_spin))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_spin,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_spin,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_spin,
                    ))
                }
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(29);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("调节器"),
    eg_name: edk::cstr!("Spin"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1028,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 10,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
