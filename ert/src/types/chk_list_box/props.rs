//! `ChkListBox` (`CPIChkListBox v1`) 属性结构与序列化实现。

use crate::runtime::ui_common::{PropReader, PropWriter};
use crate::types::list_box::{read_string_array, write_string_array};

/// Exact `CPIChkListBox v1` wire layout (`krnl2.cpp:7223-7259`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ChkListBoxProps {
    pub border: i32,
    pub sort: i32,
    pub multiple_columns: i32,
    pub row_extra: i32,
    pub only_pick_one: i32,
    pub current_selection: i32,
    pub font: Vec<u8>,
    pub values: Vec<u8>,
    pub items: Vec<String>,
}

impl Default for ChkListBoxProps {
    fn default() -> Self {
        Self {
            border: 1,
            sort: 0,
            multiple_columns: 0,
            row_extra: 0,
            only_pick_one: 0,
            current_selection: -1,
            font: Vec::new(),
            values: Vec::new(),
            items: Vec::new(),
        }
    }
}

impl ChkListBoxProps {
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
            self.sort = v;
        }
        if let Some(v) = rd.read_i32() {
            self.multiple_columns = v;
        }
        if let Some(v) = rd.read_i32() {
            self.row_extra = v;
        }
        if let Some(v) = rd.read_i32() {
            self.only_pick_one = v;
        }
        if let Some(v) = rd.read_i32() {
            self.current_selection = v;
        }
        if let Some(v) = rd.read_blob() {
            self.font = v;
        }
        if let Some(v) = rd.read_blob() {
            self.values = v;
        }
        if !read_string_array(&mut rd, &mut self.items) {
            self.reset();
            return false;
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
        wr.write_i32(self.sort);
        wr.write_i32(self.multiple_columns);
        wr.write_i32(self.row_extra);
        wr.write_i32(self.only_pick_one);
        wr.write_i32(self.current_selection);
        wr.write_blob(&self.font);
        wr.write_blob(&self.values);
        write_string_array(wr, &self.items);
    }
}
