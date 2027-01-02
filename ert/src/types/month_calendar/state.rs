//! `SysMonthCal32` Win32 声明、OLE 日期转换与 `MonthCalendarState` 状态同步。

use core::ptr;

use edk::abi::Handle;

use crate::runtime::datetime;
use crate::runtime::ui_common::{apply_control_font, resolve_back_color, w32, ScopedHFont};

use super::props::MonthCalendarProps;

#[allow(dead_code, non_camel_case_types, non_snake_case)]
pub(super) mod mc_w32 {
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

pub(super) fn systemtime_to_ole_date(st: &mc_w32::SYSTEMTIME) -> f64 {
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

fn current_local_systemtime() -> mc_w32::SYSTEMTIME {
    let mut st = mc_w32::SYSTEMTIME::default();
    unsafe {
        mc_w32::GetLocalTime(&mut st);
    }
    st.wMilliseconds = 0;
    st
}

pub(super) struct MonthCalendarState {
    pub(super) hwnd: Handle,
    pub(super) form_id: u32,
    pub(super) unit_id: u32,
    pub(super) in_design_mode: bool,
    pub(super) props: MonthCalendarProps,
    font_handle: ScopedHFont,
}

impl MonthCalendarState {
    pub(super) fn new(
        props: MonthCalendarProps,
        form_id: u32,
        unit_id: u32,
        in_design_mode: bool,
    ) -> Self {
        Self {
            hwnd: ptr::null_mut(),
            form_id,
            unit_id,
            in_design_mode,
            props,
            font_handle: ScopedHFont::default(),
        }
    }

    pub(super) unsafe fn apply_font(&mut self) {
        apply_control_font(self.hwnd, &mut self.font_handle, &self.props.font);
    }

    pub(super) unsafe fn apply_today(&self) {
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

    pub(super) unsafe fn apply_range(&self) {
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

    pub(super) unsafe fn apply_selection_range(&mut self) {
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

    pub(super) unsafe fn apply_colors(&self) {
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
