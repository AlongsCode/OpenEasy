//! 数据类型 23「月历」 (MonthCalendar)
//! `kind_tag = 0x4B00_0017`):

use core::ffi::{c_char, c_void};
use core::mem::transmute;
use core::ptr;

use edk::abi::*;

#[cfg(windows)]
use crate::runtime::datetime;
#[cfg(windows)]
use crate::runtime::ui_common::{
    apply_control_border, apply_lang_cnv_font, apply_control_font, create_window_utf8,
    ensure_common_controls, fire_unit_event_full, mark_reflected_handled, reflect_msg,
    resolve_back_color, set_blob_from_prop, w32, PropReader, PropWriter, ScopedHFont, CLR_DEFAULT,
};
#[cfg(windows)]
use crate::runtime::ui_host;

static PROPERTIES: [UnitProperty; 28] = edk::edk_host_public_props![
    edk::edk_unit_prop!("不显示今天", "NoToday", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("不圈注今天", "NoTodayCircel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("开始星期首日", "StartOfWeek", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "星期一\0星期二\0星期三\0星期四\0星期五\0星期六\0星期日\0"),
    edk::edk_unit_prop!("显示星期序号", "ShowWeekNumbers", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("滚动月数", "ScrollRate", PropertyKind::INT, PropertyState::OS_WINDOWS, "本属性指定当按下滚动按钮改变当前显示月时，一次跳过的月的数目"),
    edk::edk_unit_prop!("今天", "today", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定现行日期，如果不设定，则自动取系统时间中记录的现行日期"),
    edk::edk_unit_prop!("最小日期", "MinDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定能被显示的最小日期"),
    edk::edk_unit_prop!("最大日期", "MaxDate", PropertyKind::DATE_TIME, PropertyState::OS_WINDOWS, "指定能被显示的最大日期"),
    edk::edk_unit_prop!("允许选择多天", "AllowMultiSel", PropertyKind::BOOL, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("最多选择天数", "MaxSelCount", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), ""),
    edk::edk_unit_prop!("首选择日", "MinSelDay", PropertyKind::DATE_TIME, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定现行被选择区域的首日期。如果不允许选择多天，则本属性指定现行被选择的日期"),
    edk::edk_unit_prop!("尾选择日", "MaxSelDay", PropertyKind::DATE_TIME, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::OS_WINDOWS.raw()), "指定现行被选择区域的尾日期。如果不允许选择多天，则本属性无效"),
    edk::edk_unit_prop!("字体", "font", PropertyKind::FONT, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("文本颜色", "TextColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("背景颜色", "BackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("内背景颜色", "MonthBackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, "指定用来实际显示月历部分的背景颜色"),
    edk::edk_unit_prop!("标题颜色", "TitleColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("标题背景颜色", "TitleBackColor", PropertyKind::COLOR_BACK, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("非本月颜色", "TrailingColor", PropertyKind::COLOR, PropertyState::OS_WINDOWS, ""),
    edk::edk_unit_prop!("边框", "border", PropertyKind::PICK_INT, PropertyState::OS_WINDOWS, "", "无边框\0凹入式\0凸出式\0浅凹入式\0镜框式\0单线边框式\0"),
];

static EVENTS: [EventInfo2; 1] = [
    edk::edk_event2!("选择日期被改变", "当现行被选择的日期或区域被改变后产生此事件"),
];

#[cfg(windows)]
const MONTH_CALENDAR_KIND_TAG: u32 = 0x4B00_0017;

// 1. Private Win32 `SysMonthCal32` FFI & OLE DATE <-> SYSTEMTIME Helpers

#[cfg(windows)]
#[allow(dead_code, non_camel_case_types, non_snake_case)]
mod mc_w32 {
    pub const MCS_MULTISELECT: u32 = 0x0002;
    pub const MCS_WEEKNUMBERS: u32 = 0x0004;
    pub const MCS_NOTODAYCIRCLE: u32 = 0x0008;
    pub const MCS_NOTODAY: u32 = 0x0010;

    pub const MCM_FIRST: u32 = 0x1000;
    pub const MCM_GETCURSEL: u32 = MCM_FIRST + 1;
    pub const MCM_SETCURSEL: u32 = MCM_FIRST + 2;
    pub const MCM_GETMAXSELCOUNT: u32 = MCM_FIRST + 3;
    pub const MCM_SETMAXSELCOUNT: u32 = MCM_FIRST + 4;
    pub const MCM_GETSELRANGE: u32 = MCM_FIRST + 5;
    pub const MCM_SETSELRANGE: u32 = MCM_FIRST + 6;
    pub const MCM_SETCOLOR: u32 = MCM_FIRST + 10;
    pub const MCM_SETTODAY: u32 = MCM_FIRST + 12;
    pub const MCM_GETTODAY: u32 = MCM_FIRST + 13;
    pub const MCM_SETFIRSTDAYOFWEEK: u32 = MCM_FIRST + 15;
    pub const MCM_SETRANGE: u32 = MCM_FIRST + 18;
    pub const MCM_SETMONTHDELTA: u32 = MCM_FIRST + 20;

    pub const MCSC_BACKGROUND: usize = 0;
    pub const MCSC_TEXT: usize = 1;
    pub const MCSC_TITLEBK: usize = 2;
    pub const MCSC_TITLETEXT: usize = 3;
    pub const MCSC_MONTHBK: usize = 4;
    pub const MCSC_TRAILINGTEXT: usize = 5;

    pub const GDTR_MIN: usize = 0x0001;
    pub const GDTR_MAX: usize = 0x0002;

    pub const MCN_FIRST: u32 = 0u32.wrapping_sub(746);
    pub const MCN_SELCHANGE: u32 = MCN_FIRST.wrapping_sub(3); // -749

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
fn ole_date_to_systemtime(ole: f64) -> mc_w32::SYSTEMTIME {
    let p = datetime::date_to_ymd_hms(ole);
    mc_w32::SYSTEMTIME {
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
fn systemtime_to_ole_date(st: &mc_w32::SYSTEMTIME) -> f64 {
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
fn current_local_systemtime() -> mc_w32::SYSTEMTIME {
    let mut st = mc_w32::SYSTEMTIME::default();
    unsafe {
        mc_w32::GetLocalTime(&mut st);
    }
    st.wMilliseconds = 0;
    st
}

// 2. Exact `CPIMonthCalCtrl` v1 Wire Layout

#[cfg(windows)]
#[derive(Clone, Debug, PartialEq)]
struct MonthCalendarProps {
    hide_today: i32,
    hide_today_circle: i32,
    first_day: i32,
    week_numbers: i32,
    scroll_months: i32,
    today: f64,
    minimum: f64,
    maximum: f64,
    multi_select: i32,
    max_selection: i32,
    sel_start: f64,
    sel_end: f64,
    text_color: u32,
    background: u32,
    month_background: u32,
    title_text: u32,
    title_background: u32,
    trailing_text: u32,
    border: i32,
    font: Vec<u8>,
}

#[cfg(windows)]
impl Default for MonthCalendarProps {
    fn default() -> Self {
        Self {
            hide_today: 0,
            hide_today_circle: 0,
            first_day: 0,
            week_numbers: 0,
            scroll_months: 0,
            today: 0.0,
            minimum: 0.0,
            maximum: 0.0,
            multi_select: 0,
            max_selection: 1,
            sel_start: 0.0,
            sel_end: 0.0,
            text_color: 0,
            background: CLR_DEFAULT,
            month_background: 0x00FF_FFFF,
            title_text: 0,
            title_background: CLR_DEFAULT,
            trailing_text: 0x00C0_C0C0,
            border: 0,
            font: Vec::new(),
        }
    }
}

#[cfg(windows)]
impl MonthCalendarProps {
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
            self.hide_today = v;
        }
        if let Some(v) = rd.read_i32() {
            self.hide_today_circle = v;
        }
        if let Some(v) = rd.read_i32() {
            self.first_day = v;
        }
        if let Some(v) = rd.read_i32() {
            self.week_numbers = v;
        }
        if let Some(v) = rd.read_i32() {
            self.scroll_months = v;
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
            self.multi_select = v;
        }
        if let Some(v) = rd.read_i32() {
            self.max_selection = v;
        }
        if let Some(v) = rd.read_f64() {
            self.sel_start = v;
        }
        if let Some(v) = rd.read_f64() {
            self.sel_end = v;
        }
        if let Some(v) = rd.read_u32() {
            self.text_color = v;
        }
        if let Some(v) = rd.read_u32() {
            self.background = v;
        }
        if let Some(v) = rd.read_u32() {
            self.month_background = v;
        }
        if let Some(v) = rd.read_u32() {
            self.title_text = v;
        }
        if let Some(v) = rd.read_u32() {
            self.title_background = v;
        }
        if let Some(v) = rd.read_u32() {
            self.trailing_text = v;
        }
        if let Some(v) = rd.read_i32() {
            self.border = v;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.hide_today);
        wr.write_i32(self.hide_today_circle);
        wr.write_i32(self.first_day);
        wr.write_i32(self.week_numbers);
        wr.write_i32(self.scroll_months);
        wr.write_f64(self.today);
        wr.write_f64(self.minimum);
        wr.write_f64(self.maximum);
        wr.write_i32(self.multi_select);
        wr.write_i32(self.max_selection);
        wr.write_f64(self.sel_start);
        wr.write_f64(self.sel_end);
        wr.write_u32(self.text_color);
        wr.write_u32(self.background);
        wr.write_u32(self.month_background);
        wr.write_u32(self.title_text);
        wr.write_u32(self.title_background);
        wr.write_u32(self.trailing_text);
        wr.write_i32(self.border);
        wr.write_blob(&self.font);
    }
}

// 3. `MonthCalendarState` & Native Win32 Sync

#[cfg(windows)]
struct MonthCalendarState {
    hwnd: Handle,
    form_id: u32,
    unit_id: u32,
    in_design_mode: bool,
    props: MonthCalendarProps,
    font_handle: ScopedHFont,
}

#[cfg(windows)]
impl MonthCalendarState {
    fn new(props: MonthCalendarProps, form_id: u32, unit_id: u32, in_design_mode: bool) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
        }
    }

    unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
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
            mc_w32::MCM_SETTODAY,
            0,
            (&st as *const mc_w32::SYSTEMTIME) as isize,
        );
    }

    unsafe fn apply_range(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let mut rng = [mc_w32::SYSTEMTIME::default(); 2];
        let mut flags = 0usize;
        if self.props.minimum != 0.0 {
            rng[0] = ole_date_to_systemtime(self.props.minimum);
            flags |= mc_w32::GDTR_MIN;
        }
        if self.props.maximum != 0.0 {
            rng[1] = ole_date_to_systemtime(self.props.maximum);
            flags |= mc_w32::GDTR_MAX;
        }
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETRANGE,
            flags,
            rng.as_ptr() as isize,
        );
    }

    unsafe fn apply_selection_range(&mut self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        let start_ole = if self.props.sel_start == 0.0 {
            datetime::now_local()
        } else {
            self.props.sel_start
        };
        let mut st_start = ole_date_to_systemtime(start_ole);
        st_start.wHour = 0;
        st_start.wMinute = 0;
        st_start.wSecond = 0;
        st_start.wMilliseconds = 0;

        if self.props.multi_select == 0 {
            w32::SendMessageW(
                self.hwnd,
                mc_w32::MCM_SETCURSEL,
                0,
                (&st_start as *const mc_w32::SYSTEMTIME) as isize,
            );
            return;
        }

        let mut end_ole = if self.props.sel_end == 0.0 {
            start_ole
        } else {
            self.props.sel_end
        };
        let max_days = w32::SendMessageW(self.hwnd, mc_w32::MCM_GETMAXSELCOUNT, 0, 0) as i64;
        let diff_days = datetime::ole_to_linear(end_ole) - datetime::ole_to_linear(start_ole);
        if max_days > 0 && diff_days > (max_days as f64) {
            let clamped_lin =
                datetime::ole_to_linear(start_ole) + ((max_days - 1).max(0) as f64);
            end_ole = datetime::linear_to_ole(clamped_lin);
            if self.props.sel_end != 0.0 {
                self.props.sel_end = end_ole;
            }
        }
        if end_ole < start_ole {
            end_ole = start_ole;
        }

        let mut st_end = ole_date_to_systemtime(end_ole);
        st_end.wHour = 0;
        st_end.wMinute = 0;
        st_end.wSecond = 0;
        st_end.wMilliseconds = 0;
        let rng = [st_start, st_end];
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETSELRANGE,
            0,
            rng.as_ptr() as isize,
        );
    }

    unsafe fn apply_colors(&self) {
        if self.hwnd.is_null() || w32::IsWindow(self.hwnd) == 0 {
            return;
        }
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_TEXT,
            (self.props.text_color & 0x00FF_FFFF) as isize,
        );
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_BACKGROUND,
            resolve_back_color(self.props.background) as isize,
        );
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_MONTHBK,
            resolve_back_color(self.props.month_background) as isize,
        );
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_TITLETEXT,
            (self.props.title_text & 0x00FF_FFFF) as isize,
        );
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_TITLEBK,
            resolve_back_color(self.props.title_background) as isize,
        );
        w32::SendMessageW(
            self.hwnd,
            mc_w32::MCM_SETCOLOR,
            mc_w32::MCSC_TRAILINGTEXT,
            (self.props.trailing_text & 0x00FF_FFFF) as isize,
        );
    }
}

// 4. Subclass Message Handler (Reflected `MCN_SELCHANGE`)

#[cfg(windows)]
unsafe fn month_calendar_msg_handler(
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
        let code = (*(lparam as *const w32::NMHDR)).code;
        if code == mc_w32::MCN_SELCHANGE {
            mark_reflected_handled(hwnd, msg);
            let (in_design, form_id, unit_id) = {
                let st = &*(state_raw as *const MonthCalendarState);
                (st.in_design_mode, st.form_id, st.unit_id)
            };
            if !in_design {
                let _ = fire_unit_event_full(form_id, unit_id, 0, &[]);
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
unsafe fn month_calendar_on_nc_destroy(state_raw: *mut c_void, _hwnd: Handle) {
    if !state_raw.is_null() {
        let st = &mut *(state_raw as *mut MonthCalendarState);
        st.hwnd = ptr::null_mut();
    }
}

// 5. `ITF_*` Component Callbacks

#[cfg(windows)]
#[allow(clippy::too_many_arguments)]
unsafe extern "system" fn create_month_calendar(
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

    let mut props = MonthCalendarProps::default();
    if !props.load(all_data, all_data_size) {
        return 0;
    }

    let in_design = bl_in_design_mode != 0;
    let mut style = dw_style | w32::WS_CHILD | w32::WS_CLIPSIBLINGS;
    if props.hide_today == 1 {
        style |= mc_w32::MCS_NOTODAY;
    }
    if props.hide_today_circle == 1 {
        style |= mc_w32::MCS_NOTODAYCIRCLE;
    }
    if props.week_numbers == 1 {
        style |= mc_w32::MCS_WEEKNUMBERS;
    }
    if props.multi_select == 1 {
        style |= mc_w32::MCS_MULTISELECT;
    }

    let hwnd = create_window_utf8(
        0,
        "SysMonthCal32",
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

    let mut state = Box::new(MonthCalendarState::new(
        props,
        win_form_id,
        unit_id,
        in_design,
    ));
    state.hwnd = hwnd;
    state.apply_font();
    w32::SendMessageW(
        hwnd,
        mc_w32::MCM_SETFIRSTDAYOFWEEK,
        0,
        state.props.first_day.clamp(0, 6) as isize,
    );
    w32::SendMessageW(
        hwnd,
        mc_w32::MCM_SETMONTHDELTA,
        state.props.scroll_months.clamp(0, 1200) as usize,
        0,
    );
    state.apply_today();
    state.apply_range();
    w32::SendMessageW(
        hwnd,
        mc_w32::MCM_SETMAXSELCOUNT,
        state.props.max_selection.max(1) as usize,
        0,
    );
    state.apply_selection_range();
    state.apply_colors();
    apply_control_border(hwnd, state.props.border);

    let hunit = ui_host::register_native_unit(
        hwnd,
        h_parent_raw,
        win_form_id,
        unit_id,
        in_design,
        MONTH_CALENDAR_KIND_TAG,
        state,
        Some(month_calendar_msg_handler),
        None,
        Some(month_calendar_on_nc_destroy),
    );
    if hunit == 0 {
        w32::DestroyWindow(hwnd);
        return 0;
    }
    hunit
}

#[cfg(windows)]
unsafe extern "system" fn notify_property_changed_month_calendar(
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
    ui_host::with_unit_state::<MonthCalendarState, Bool>(h_unit, MONTH_CALENDAR_KIND_TAG, |st| {
        match index {
            0 | 1 | 3 | 8 => {
                let nv = if val.bool_val != 0 { 1 } else { 0 };
                let field = match index {
                    0 => &mut st.props.hide_today,
                    1 => &mut st.props.hide_today_circle,
                    3 => &mut st.props.week_numbers,
                    _ => &mut st.props.multi_select,
                };
                let chg = *field != nv;
                *field = nv;
                return if chg { 1 } else { 0 };
            }
            2 => {
                st.props.first_day = val.int_val.clamp(0, 6);
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETFIRSTDAYOFWEEK,
                    0,
                    st.props.first_day as isize,
                );
            }
            4 => {
                st.props.scroll_months = val.int_val.clamp(0, 1200);
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETMONTHDELTA,
                    st.props.scroll_months as usize,
                    0,
                );
            }
            5 => {
                st.props.today = val.date_time;
                st.apply_today();
            }
            6 => {
                st.props.minimum = val.date_time;
                st.apply_range();
            }
            7 => {
                st.props.maximum = val.date_time;
                st.apply_range();
            }
            9 => {
                st.props.max_selection = val.int_val.max(1);
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETMAXSELCOUNT,
                    st.props.max_selection as usize,
                    0,
                );
                st.apply_selection_range();
            }
            10 => {
                st.props.sel_start = val.date_time;
                st.apply_selection_range();
            }
            11 => {
                st.props.sel_end = val.date_time;
                st.apply_selection_range();
            }
            12 => {
                if !set_blob_from_prop(&mut st.props.font, val) {
                    return 0;
                }
                st.apply_font();
            }
            13 => {
                st.props.text_color = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_TEXT,
                    (st.props.text_color & 0x00FF_FFFF) as isize,
                );
            }
            14 => {
                st.props.background = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_BACKGROUND,
                    resolve_back_color(st.props.background) as isize,
                );
            }
            15 => {
                st.props.month_background = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_MONTHBK,
                    resolve_back_color(st.props.month_background) as isize,
                );
            }
            16 => {
                st.props.title_text = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_TITLETEXT,
                    (st.props.title_text & 0x00FF_FFFF) as isize,
                );
            }
            17 => {
                st.props.title_background = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_TITLEBK,
                    resolve_back_color(st.props.title_background) as isize,
                );
            }
            18 => {
                st.props.trailing_text = val.color;
                w32::SendMessageW(
                    st.hwnd,
                    mc_w32::MCM_SETCOLOR,
                    mc_w32::MCSC_TRAILINGTEXT,
                    (st.props.trailing_text & 0x00FF_FFFF) as isize,
                );
            }
            19 => {
                st.props.border = val.int_val.clamp(0, 5);
                apply_control_border(st.hwnd, st.props.border);
            }
            _ => return 0,
        }
        0
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_property_data_month_calendar(
    h_unit: HUnit,
    index: i32,
    out: *mut UnitPropertyValue,
) -> Bool {
    if out.is_null() {
        return 0;
    }
    let out_ref = &mut *out;
    ui_host::with_unit_state::<MonthCalendarState, Bool>(h_unit, MONTH_CALENDAR_KIND_TAG, |st| {
        match index {
            0 => out_ref.bool_val = if st.props.hide_today != 0 { 1 } else { 0 },
            1 => out_ref.bool_val = if st.props.hide_today_circle != 0 { 1 } else { 0 },
            2 => out_ref.int_val = st.props.first_day,
            3 => out_ref.bool_val = if st.props.week_numbers != 0 { 1 } else { 0 },
            4 => out_ref.int_val = st.props.scroll_months,
            5 => {
                if st.in_design_mode {
                    out_ref.date_time = st.props.today;
                } else {
                    let mut sys = mc_w32::SYSTEMTIME::default();
                    out_ref.date_time = if w32::SendMessageW(
                        st.hwnd,
                        mc_w32::MCM_GETTODAY,
                        0,
                        (&mut sys as *mut mc_w32::SYSTEMTIME) as isize,
                    ) != 0
                    {
                        systemtime_to_ole_date(&sys)
                    } else {
                        0.0
                    };
                }
            }
            6 => out_ref.date_time = st.props.minimum,
            7 => out_ref.date_time = st.props.maximum,
            8 => out_ref.bool_val = if st.props.multi_select != 0 { 1 } else { 0 },
            9 => out_ref.int_val = st.props.max_selection,
            10 | 11 => {
                if st.in_design_mode {
                    out_ref.date_time = if index == 10 {
                        st.props.sel_start
                    } else {
                        st.props.sel_end
                    };
                } else if st.props.multi_select != 0 {
                    let mut rng = [mc_w32::SYSTEMTIME::default(); 2];
                    if w32::SendMessageW(
                        st.hwnd,
                        mc_w32::MCM_GETSELRANGE,
                        0,
                        rng.as_mut_ptr() as isize,
                    ) != 0
                    {
                        out_ref.date_time = systemtime_to_ole_date(if index == 10 {
                            &rng[0]
                        } else {
                            &rng[1]
                        });
                    } else {
                        out_ref.date_time = 0.0;
                    }
                } else {
                    let mut sys = mc_w32::SYSTEMTIME::default();
                    out_ref.date_time = if w32::SendMessageW(
                        st.hwnd,
                        mc_w32::MCM_GETCURSEL,
                        0,
                        (&mut sys as *mut mc_w32::SYSTEMTIME) as isize,
                    ) != 0
                    {
                        systemtime_to_ole_date(&sys)
                    } else {
                        0.0
                    };
                }
            }
            12 => {
                out_ref.data = UnitPropertyBinary {
                    data: if st.props.font.is_empty() {
                        ptr::null_mut()
                    } else {
                        st.props.font.as_mut_ptr()
                    },
                    data_size: st.props.font.len() as i32,
                };
            }
            13 => out_ref.color = st.props.text_color,
            14 => out_ref.color = st.props.background,
            15 => out_ref.color = st.props.month_background,
            16 => out_ref.color = st.props.title_text,
            17 => out_ref.color = st.props.title_background,
            18 => out_ref.color = st.props.trailing_text,
            19 => out_ref.int_val = st.props.border,
            _ => return 0,
        }
        1
    })
    .unwrap_or(0)
}

#[cfg(windows)]
unsafe extern "system" fn get_all_property_data_month_calendar(h_unit: HUnit) -> Handle {
    ui_host::with_unit_state::<MonthCalendarState, Handle>(h_unit, MONTH_CALENDAR_KIND_TAG, |st| {
        let mut wr = PropWriter::with_capacity(128 + st.props.font.len());
        st.props.save(&mut wr);
        wr.to_hglobal(None)
    })
    .unwrap_or(ptr::null_mut())
}

#[cfg(windows)]
unsafe extern "system" fn lang_cnv_month_calendar(
    all_data: *mut Byte,
    all_data_size: *mut i32,
    fn_cnv: Option<PfnCnv>,
    param: isize,
) -> Handle {
    if all_data_size.is_null() || fn_cnv.is_none() {
        return ptr::null_mut();
    }
    let mut p = MonthCalendarProps::default();
    if !p.load(all_data, *all_data_size) {
        return ptr::null_mut();
    }
    apply_lang_cnv_font(&mut p.font, fn_cnv, param);
    let mut wr = PropWriter::with_capacity(128 + p.font.len());
    p.save(&mut wr);
    wr.to_hglobal(Some(&mut *all_data_size))
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = krnln,
    eg = MonthCalendar,
    |id| {
        #[cfg(windows)]
        {
            match id {
                InterfaceId::CREATE_UNIT => {
                    Some(transmute::<PfnCreateUnit, PfnInterface>(create_month_calendar))
                }
                InterfaceId::NOTIFY_PROPERTY_CHANGED => {
                    Some(transmute::<PfnNotifyPropertyChanged, PfnInterface>(
                        notify_property_changed_month_calendar,
                    ))
                }
                InterfaceId::GET_ALL_PROPERTY_DATA => {
                    Some(transmute::<PfnGetAllPropertyData, PfnInterface>(
                        get_all_property_data_month_calendar,
                    ))
                }
                InterfaceId::GET_PROPERTY_DATA => {
                    Some(transmute::<PfnGetPropertyData, PfnInterface>(
                        get_property_data_month_calendar,
                    ))
                }
                InterfaceId::LANG_CNV => {
                    Some(transmute::<PfnLangCnv, PfnInterface>(lang_cnv_month_calendar))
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

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(23);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("月历"),
    eg_name: edk::cstr!("MonthCalendar"),
    explain: core::ptr::null(),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::CANNOT_GET_FOCUS.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 1018,
    event_count: 1,
    event_begin: EVENTS.as_ptr(),
    property_count: 28,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
