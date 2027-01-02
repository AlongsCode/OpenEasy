//! `CommonDlg` (`CPICommonDlg` v1) 二进制属性结构与序列化实现。

use crate::runtime::ui_common::{PropReader, PropWriter};

use super::cdlg_w32;

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct CommonDlgProps {
    pub style: i32,
    pub filter_index: i32,
    pub create_prompt: i32,
    pub file_must_exist: i32,
    pub overwrite_prompt: i32,
    pub path_must_exist: i32,
    pub no_change_dir: i32,
    pub font_color: u32,
    pub font_bold: i32,
    pub font_italic: i32,
    pub strike_out: i32,
    pub underline: i32,
    pub font_size: i32,
    pub help_command: i32,
    pub help_context: i32,
    pub caption: String,
    pub file_name: String,
    pub filter: String,
    pub initial_dir: String,
    pub def_ext: String,
    pub font_name: String,
    pub help_file: String,
}

impl Default for CommonDlgProps {
    fn default() -> Self {
        Self {
            style: 0,
            filter_index: 0,
            create_prompt: 0,
            file_must_exist: 1,
            overwrite_prompt: 1,
            path_must_exist: 1,
            no_change_dir: 0,
            font_color: 0,
            font_bold: 0,
            font_italic: 0,
            strike_out: 0,
            underline: 0,
            font_size: 0,
            help_command: 0,
            help_context: 0,
            caption: String::new(),
            file_name: String::new(),
            filter: String::new(),
            initial_dir: String::new(),
            def_ext: String::new(),
            font_name: String::new(),
            help_file: String::new(),
        }
    }
}

impl CommonDlgProps {
    fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let mut rd = unsafe { PropReader::from_raw(data, size) };
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() { self.style = v; }
        if let Some(v) = rd.read_i32() { self.filter_index = v; }
        if let Some(v) = rd.read_i32() { self.create_prompt = v; }
        if let Some(v) = rd.read_i32() { self.file_must_exist = v; }
        if let Some(v) = rd.read_i32() { self.overwrite_prompt = v; }
        if let Some(v) = rd.read_i32() { self.path_must_exist = v; }
        if let Some(v) = rd.read_i32() { self.no_change_dir = v; }
        if let Some(v) = rd.read_u32() { self.font_color = v; }
        if let Some(v) = rd.read_i32() { self.font_bold = v; }
        if let Some(v) = rd.read_i32() { self.font_italic = v; }
        if let Some(v) = rd.read_i32() { self.strike_out = v; }
        if let Some(v) = rd.read_i32() { self.underline = v; }
        if let Some(v) = rd.read_i32() { self.font_size = v; }
        if let Some(v) = rd.read_i32() { self.help_command = v; }
        if let Some(v) = rd.read_i32() { self.help_context = v; }
        if let Some(s) = rd.read_string(false) { self.caption = s; }
        if let Some(s) = rd.read_string(false) { self.file_name = s; }
        if let Some(s) = rd.read_string(false) { self.filter = s; }
        if let Some(s) = rd.read_string(false) { self.initial_dir = s; }
        if let Some(s) = rd.read_string(false) { self.def_ext = s; }
        if let Some(s) = rd.read_string(false) { self.font_name = s; }
        if let Some(s) = rd.read_string(false) { self.help_file = s; }
        if !rd.is_ok() {
            self.reset();
            return false;
        }
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.style);
        wr.write_i32(self.filter_index);
        wr.write_i32(self.create_prompt);
        wr.write_i32(self.file_must_exist);
        wr.write_i32(self.overwrite_prompt);
        wr.write_i32(self.path_must_exist);
        wr.write_i32(self.no_change_dir);
        wr.write_u32(self.font_color);
        wr.write_i32(self.font_bold);
        wr.write_i32(self.font_italic);
        wr.write_i32(self.strike_out);
        wr.write_i32(self.underline);
        wr.write_i32(self.font_size);
        wr.write_i32(self.help_command);
        wr.write_i32(self.help_context);
        wr.write_string(&self.caption);
        wr.write_string(&self.file_name);
        wr.write_string(&self.filter);
        wr.write_string(&self.initial_dir);
        wr.write_string(&self.def_ext);
        wr.write_string(&self.font_name);
        wr.write_string(&self.help_file);
    }

    pub(super) fn compute_ofn_flags(&self) -> u32 {
        let mut flags = cdlg_w32::OFN_HIDEREADONLY | cdlg_w32::OFN_EXPLORER;
        if self.create_prompt != 0 {
            flags |= cdlg_w32::OFN_CREATEPROMPT;
        }
        if self.file_must_exist != 0 {
            flags |= cdlg_w32::OFN_FILEMUSTEXIST;
        }
        if self.overwrite_prompt != 0 {
            flags |= cdlg_w32::OFN_OVERWRITEPROMPT;
        }
        if self.path_must_exist != 0 {
            flags |= cdlg_w32::OFN_PATHMUSTEXIST;
        }
        if self.no_change_dir != 0 {
            flags |= cdlg_w32::OFN_NOCHANGEDIR;
        }
        flags
    }
}
