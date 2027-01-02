//! `ComboBox` (`CPIComboBox v1..v3`) 属性结构与序列化实现。

use crate::runtime::ui_common::{PropReader, PropWriter};
use crate::types::list_box::{read_string_array, write_string_array};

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
