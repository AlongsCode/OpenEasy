//! 数据类型 22「日期框」 (DatePicker)
//! `kind_tag = 0x4B00_0016`):

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;
#[cfg(windows)]
use std::time::{Duration, Instant};

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::datetime;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, apply_lang_cnv_string, apply_control_font,
    create_window_utf8, cstr_to_string, ensure_common_controls, fire_unit_event_full,
    mark_reflected_handled, reflect_msg, set_blob_from_prop, write_cstring_cache, w32, PropReader,
    PropWriter, ScopedHFont,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 17] = edk::edk_host_public_props![
    edk::edk_unit_prop!("允许编辑", "AllowEdit", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("附件类型", "SubType", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "下拉月历\0调节器\0"),
    edk::edk_unit_prop!("今天", "today", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定或读取现行日期，如果不设定，则自动取现行日期"),
    edk::edk_unit_prop!("最小日期", "MinDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最大日期", "MaxDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
    edk::edk_unit_prop!("数据源", "DataSource", PropertyKind::DATA_SOURCE, PropertyState::OS_WINDOWS, "指定提供数据的数据源组件名"),
    edk::edk_unit_prop!("数据列", "DataCol", PropertyKind::DATA_COLUMN, PropertyState::OS_WINDOWS, "指定数据源中的数据列，可以是列名或以1开始的列序号文本"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("选择日期被改变", "当现行被选择的日期被改变后产生此事件"),
];

#[cfg(windows)]
const DATE_PICKER_KIND_TAG: u32 = 0x4B00_0016;
#[cfg(windows)]
const K_MSG_DATE_PICKER_CHANGE: u32 = 0x8099;

// 1. Private Win32 `SysDateTimePick32` FFI & OLE DATE <-> SYSTEMTIME Helpers

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod dp_w32 {
    pub const DTS_UPDOWN: u32 = 0x0001;
    pub const DTS_LONGDATEFORMAT: u32 = 0x0004;
    pub const DTS_APPCANPARSE: u32 = 0x0010;

    pub const DTM_FIRST: u32 = 0x1000;
    pub const DTM_GETSYSTEMTIME: u32 = DTM_FIRST + 1;
    pub const DTM_SETSYSTEMTIME: u32 = DTM_FIRST + 2;
    pub const DTM_SETRANGE: u32 = DTM_FIRST + 4;

    pub const GDT_VALID: usize = 0;
    pub const GDTR_MIN: usize = 0x0001;
    pub const GDTR_MAX: usize = 0x0002;

    pub const NM_SETFOCUS: u32 = 0u32.wrapping_sub(7);
    pub const NM_KILLFOCUS: u32 = 0u32.wrapping_sub(8);
    pub const DTN_FIRST2: u32 = 0u32.wrapping_sub(753);
    pub const DTN_DATETIMECHANGE: u32 = DTN_FIRST2.wrapping_sub(6); // -759

    #[repr(C)]
    #[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
    pub struct SYSTEMTIME {
        pub wYear: u16,
        pub wMonth: u16,
        pub wDayOfWeek: u16,
        pub wDay: u16,
        pub wHour: u16,
        pub wMinute: u16,
        pub wSecond: u16,
        pub wMilliseconds: u16,
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetLocalTime(lp_system_time: *mut SYSTEMTIME);
    }
}

#[cfg(windows)]
fn ole_date_to_systemtime(ole: f64) -> dp_w32::SYSTEMTIME {
    let p = datetime::date_to_ymd_hms(ole);
    dp_w32::SYSTEMTIME {
        wYear: p.year.clamp(1601, 9999) as u16,
        wMonth: p.month.clamp(1, 12) as u16,
        wDayOfWeek: ((p.weekday - 1).rem_euclid(7)) as u16,
        wDay: p.day.clamp(1, 31) as u16,
        wHour: p.hour.clamp(0, 23) as u16,
        wMinute: p.minute.clamp(0, 59) as u16,
        wSecond: p.second.clamp(0, 59) as u16,
        wMilliseconds: 0,
    }
}

#[cfg(windows)]
fn systemtime_to_ole_date(st: &dp_w32::SYSTEMTIME) -> f64 {
    if st.wYear < 100
        || st.wYear > 9999
        || st.wMonth < 1
        || st.wMonth > 12
        || st.wDay < 1
        || st.wDay > 31
    {
        return 0.0;
    }
    datetime::ymd_hms_to_date(
        st.wYear as i32,
        st.wMonth as i32,
        st.wDay as i32,
        st.wHour as i32,
        st.wMinute as i32,
        st.wSecond as i32,
    )
}

#[cfg(windows)]
fn current_local_systemtime() -> dp_w32::SYSTEMTIME {
    let mut st = dp_w32::SYSTEMTIME::default();
    unsafe {
        dp_w32::GetLocalTime(&mut st);
    }
    st.wMilliseconds = 0;
    st
}

// 2. Exact `CPIDateTimePicker` v1..v2 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq)]
struct DatePickerProps {
    allow_edit: i32,
    accessory: i32, // 0=下拉月历, 1=调节器
    today: f64,
    minimum: f64,
    maximum: f64,
    border: i32,
    font: Vec<u8>,
    source: String,
    column: String,
}

#[cfg(windows)]
impl Default for DatePickerProps {
    fn default() -> Self {
        Self {
            allow_edit: 0,
            accessory: 0,
            today: 0.0,
            minimum: 0.0,
            maximum: 0.0,
            border: 1,
            font: Vec::new(),
            source: String::new(),
            column: String::new(),
        }
    }
}

#[cfg(windows)]
impl DatePickerProps {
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
        if version > 2 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.allow_edit = v;
        }
        if let Some(v) = rd.read_i32() {
            self.accessory = v;
        }
        if let Some(v) = rd.read_f64() {
            self.today = v;
        }
        if let Some(v) = rd.read_f64() {
            self.minimum = v;
        }
        if let Some(v) = rd.read_f64() {
            self.maximum = v;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if version == 2 {
            if let Some(s) = rd.read_string(false) {
                self.source = s;
            }
            if let Some(s) = rd.read_string(false) {
                self.column = s;
            }
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(2);
        wr.write_i32(self.allow_edit);
        wr.write_i32(self.accessory);
        wr.write_f64(self.today);
        wr.write_f64(self.minimum);
        wr.write_f64(self.maximum);
        wr.write_i32(self.border);
        wr.write_blob(&self.font);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
    }
}

// 3. `DatePickerState` & Native Win32 Sync

#[cfg(windows)]
use crate::types::data_src::{self, RecordBinding};

#[cfg(windows)]
struct DatePickerState {
    binding: RecordBinding,
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: DatePickerProps,
    font_handle: ScopedHFont,
    source_cache: Vec<u8>,
    column_cache: Vec<u8>,
    in_change_ev: bool,
    binding_refresh: bool,
    last_ev_instant: Option<Instant>,
}

#[cfg(windows)]
impl DatePickerState {
    fn new(props: DatePickerProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
            binding: RecordBinding::default(),
        source_cache: Vec::new(),
            column_cache: Vec::new(),
            in_change_ev: false,
            binding_refresh: false,
            last_ev_instant: None,
        }
    }

    unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
    }

    unsafe fn apply_range(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut rng = [dp_w32::SYSTEMTIME::default(); 2];
        let mut flags = 0usize;
        if self.props.minimum != 0.0 {
            rng[0] = ole_date_to_systemtime(self.props.minimum);
            flags |= dp_w32::GDTR_MIN;
        }
        if self.props.maximum != 0.0 {
            rng[1] = ole_date_to_systemtime(self.props.maximum);
            flags |= dp_w32::GDTR_MAX;
        }
        w32::SendMessageW(
            self.hwnd,
            dp_w32::DTM_SETRANGE,
            flags,
            rng.as_ptr() as isize,
        );
    }

    unsafe fn apply_today(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let st = if self.props.today == 0.0 {
            current_local_systemtime()
        } else {
            ole_date_to_systemtime(self.props.today)
        };
        w32::SendMessageW(
            self.hwnd,
            dp_w32::DTM_SETSYSTEMTIME,
            dp_w32::GDT_VALID,
            (&st as *const dp_w32::SYSTEMTIME) as isize,
        );
    }

    unsafe fn read_current_date(&self) -> f64 {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return self.props.today;
        }
        let mut st = dp_w32::SYSTEMTIME::default();
        if w32::SendMessageW(
            self.hwnd,
            dp_w32::DTM_GETSYSTEMTIME,
            0,
            (&mut st as *mut dp_w32::SYSTEMTIME) as isize,
        ) == (dp_w32::GDT_VALID as isize)
        {
            systemtime_to_ole_date(&st)
        } else {
            0.0
        }
    }
}

// 4. Subclass Message Handler (Reflected `WM_NOTIFY` + Debounced Event 0)

#[cfg(windows)]
unsafe fn date_picker_msg_handler(
    state_raw: *mut c_void,
    hwnd: Handle,
    msg: u32,
    wparam: usize,
    lparam: isize,
) -> Option<isize> {
    if state_raw.is_null() {
        return None;
    }

    if msg == data_src::WM_BOUND_RECORD_CHANGED {
        let st = state_raw as *mut DatePickerState;
        if let Some(date) = (*st).binding.text(&(*st).props.column)
            .and_then(|text| datetime::parse_datetime_utf8(&text))
        {
            (*st).props.today = date;
            (*st).binding_refresh = true;
            let time = ole_date_to_systemtime(date);
            w32::SendMessageW(hwnd, dp_w32::DTM_SETSYSTEMTIME, dp_w32::GDT_VALID,
                (&time as *const dp_w32::SYSTEMTIME) as isize);
            (*st).binding_refresh = false;
        }
        return Some(0);
    }
    if msg == reflect_msg(w32::WM_NOTIFY) {
        if lparam == 0 {
            return None;
        }
        let code = (*(lparam as *const w32::NMHDR)).code;
        let (in_design, form_id, unit_id) = {
            let st = &*(state_raw as *const DatePickerState);
            (st.in_design_mode, st.form_id, st.unit_id)
        };
        match code {
            dp_w32::DTN_DATETIMECHANGE => {
                mark_reflected_handled(hwnd, msg);
                if !in_design && !hwnd.is_null() && !(*(state_raw as *const DatePickerState)).binding_refresh {
                    w32::PostMessageW(hwnd, K_MSG_DATE_PICKER_CHANGE, 0, 0);
                }
                return Some(0);
            }
            dp_w32::NM_KILLFOCUS => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, -8, &[]);
                }
                return Some(0);
            }
            dp_w32::NM_SETFOCUS => {
                mark_reflected_handled(hwnd, msg);
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, -7, &[]);
                }
                return Some(0);
            }
            _ => return None,
        }
    }

    match msg {
        K_MSG_DATE_PICKER_CHANGE => {
            let now = Instant::now();
            let (should_fire, in_design, form_id, unit_id) = {
                let st = &mut *(state_raw as *mut DatePickerState);
                let elapsed_ok = st
                    .last_ev_instant
                    .map(|prev| now.saturating_duration_since(prev) > Duration::from_millis(100))
                    .unwrap_or(true);
                if !st.in_change_ev && elapsed_ok {
                    st.in_change_ev = true;
                    (true, st.in_design_mode, st.form_id, st.unit_id)
                } else {
                    st.last_ev_instant = Some(now);
                    (false, st.in_design_mode, st.form_id, st.unit_id)
                }
            };
            if should_fire {
                if !in_design {
                    let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
                }
                if w32::IsWindow(hwnd) != 0 && ui_host::find_hunit_by_hwnd(hwnd) != 0 {
                    let st = &mut *(state_raw as *mut DatePickerState);
                    st.in_change_ev = false;
                    st.last_ev_instant = Some(Instant::now());
                }
            }
            Some(0)
        }
        // Focus is reported via NM_SETFOCUS / NM_KILLFOCUS (bypass core_common WM_*FOCUS).
        w32::WM_SETFOCUS | w32::WM_KILLFOCUS => {
            Some(w32::DefSubclassProc(hwnd, msg, wparam, lparam))
        }
        0x806F | 0x8070 | 0x8076 => Some(0),
        _ => None,
    }
}

#[cfg(windows)]
unsafe fn date_picker_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut DatePickerState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_date_picker(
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
    ensure_common_controls();

    let mut props = DatePickerProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS | dp_w32::DTS_LONGDATEFORMAT;
    if props.allow_edit == 1 {
        style |= dp_w32::DTS_APPCANPARSE;
    }
    if props.accessory == 1 {
        style |= dp_w32::DTS_UPDOWN;
    }

    let hwnd = create_window_utf8(
        0,
        "SysDateTimePick32",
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

    let mut state = Box::new(DatePickerState::new(props, win_form_id, unit_id, in_design));
    state.hwnd = hwnd;
    state.apply_font();
    state.apply_range();
    state.apply_today();
    state.binding = RecordBinding::new(hwnd, win_form_id, in_design, &state.props.source);
    apply_control_border(hwnd, state.props.border);

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        DATE_PICKER_KIND_TAG,
        state,
        Some(date_picker_msg_handler),
        None,
        Some(date_picker_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_date_picker(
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
    ui_host::with_unit_state::<DatePickerState, Bool>(h_unit, DATE_PICKER_KIND_TAG, |st| {
        match index {
            0 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                let chg = st.props.allow_edit != nv;
                st.props.allow_edit = nv;
                return if chg { 1 } else { 0 };
            }
            1 => {
                let nv = val.int_val.clamp(0, 1);
                let chg = st.props.accessory != nv;
                st.props.accessory = nv;
                return if chg { 1 } else { 0 };
            }
            2 => {
                st.props.today = val.date_time;
                st.apply_today();
            }
            3 => {
                st.props.minimum = val.date_time;
                st.apply_range();
            }
            4 => {
                st.props.maximum = val.date_time;
                st.apply_range();
            }
            5 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
            }
            6 => {
                st.props.border = val.int_val.clamp(0, 5);
                apply_control_border(st.hwnd, st.props.border);
            }
            7 => {
                st.props.source = cstr_to_string(val.text);
                st.binding.set_source(&st.props.source);
            }
            8 => {
                st.props.column = cstr_to_string(val.text);
                st.binding.refresh();
            }
            _ => return 0,
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_date_picker(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<DatePickerState, Bool>(h_unit, DATE_PICKER_KIND_TAG, |st| {
        match index {
            0 => out_ref.bool_val = if st.props.allow_edit != 0 { 1 } else { 0 },
            1 => out_ref.int_val = st.props.accessory,
            2 => {
                out_ref.date_time = if st.in_design_mode {
                    st.props.today
                } else {
                    st.read_current_date()
                };
            }
            3 => out_ref.date_time = st.props.minimum,
            4 => out_ref.date_time = st.props.maximum,
            5 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            6 => out_ref.int_val = st.props.border,
            7 => out_ref.text = write_cstring_cache(&mut st.source_cache, &st.props.source),
            8 => out_ref.text = write_cstring_cache(&mut st.column_cache, &st.props.column),
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_date_picker(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<DatePickerState, Handle>(h_unit, DATE_PICKER_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(
            72 + st.props.font.len() + st.props.source.len() + st.props.column.len(),
        );
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_date_picker(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = DatePickerProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    apply_lang_cnv_string(&mut p.source, fn_cnv, param);
    apply_lang_cnv_string(&mut p.column, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(72 + p.font.len() + p.source.len() + p.column.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = DatePicker,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_date_picker))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_date_picker,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_date_picker,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_date_picker,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_date_picker))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(22);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("日期框"),
    eg_name: edk::cstr!("DatePicker"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1017,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 17,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use core::mem::size_of;

    #[test]
    fn date_picker_wire_v1_v2_and_ole_systemtime_roundtrip() {
        assert_eq!(size_of::<dp_w32::SYSTEMTIME>(), 16);

        let d = datetime::ymd_hms_to_date(2026, 12, 8, 9, 45, 30);
        let st = ole_date_to_systemtime(d);
        assert_eq!((st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond), (2026, 12, 8, 9, 45, 30));
        let back = systemtime_to_ole_date(&st);
        assert!((back - d).abs() < 1e-6);

        let mut p = DatePickerProps::default();
        p.allow_edit = 1;
        p.accessory = 1;
        p.today = d;
        p.minimum = datetime::ymd_hms_to_date(2020, 1, 1, 0, 0, 0);
        p.maximum = datetime::ymd_hms_to_date(2030, 12, 31, 0, 0, 0);
        p.border = 3;
        p.font = vec![0x22; 60];
        p.source = "数据源1".to_owned();
        p.column = "出生日期".to_owned();

        let mut wr = PropWriter::new();
        p.save(&mut wr);
        let bytes = wr.bytes();

        let mut p2 = DatePickerProps::default();
        assert!(p2.load(bytes.as_ptr(), bytes.len() as i32));
        assert_eq!(p, p2);

        // v1 legacy stream without source/column
        let mut wr1 = PropWriter::new();
        wr1.write_u32(1);
        wr1.write_i32(0);
        wr1.write_i32(1);
        wr1.write_f64(d);
        wr1.write_f64(0.0);
        wr1.write_f64(0.0);
        wr1.write_i32(2);
        wr1.write_blob(&[]);
        let b1 = wr1.bytes();
        let mut p1 = DatePickerProps::default();
        assert!(p1.load(b1.as_ptr(), b1.len() as i32));
        assert_eq!(p1.accessory, 1);
        assert_eq!(p1.border, 2);
        assert!(p1.source.is_empty());
    }

}
