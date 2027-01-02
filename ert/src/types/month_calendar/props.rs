//! `CPIMonthCalCtrl` v1 属性序列化与反序列化。

use crate::runtime::ui_common::{PropReader, PropWriter, CLR_DEFAULT};

#[derive(Clone, Debug, PartialEq)]
pub(super) struct MonthCalendarProps {
    pub(super) hide_today: i32,
    pub(super) hide_today_circle: i32,
    pub(super) first_day: i32,
    pub(super) week_numbers: i32,
    pub(super) scroll_months: i32,
    pub(super) today: f64,
    pub(super) minimum: f64,
    pub(super) maximum: f64,
    pub(super) multi_select: i32,
    pub(super) max_selection: i32,
    pub(super) sel_start: f64,
    pub(super) sel_end: f64,
    pub(super) text_color: u32,
    pub(super) background: u32,
    pub(super) month_background: u32,
    pub(super) title_text: u32,
    pub(super) title_background: u32,
    pub(super) trailing_text: u32,
    pub(super) border: i32,
    pub(super) font: Vec<u8>,
}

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

impl MonthCalendarProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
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

    pub(super) fn save(&self, wr: &mut PropWriter) {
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
