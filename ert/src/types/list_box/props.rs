//! `ListBox` 属性序列化与共享的 MFC `CArchive` 字符串数组读写辅助函数。

use core::ptr;

use edk::abi::*;

use crate::runtime::ui_common::{self, PropReader, PropWriter};

/// Reads an exact MFC `CArchive::ReadCount` + `SerializeCString` string array.
pub(crate) fn read_string_array(rd: &mut PropReader<'_>, out: &mut Vec<String>) -> bool {
    out.clear();
    let Some(wcount) = rd.read_u16() else {
        return false;
    };
    let count: u32 = if wcount == 0xFFFF {
        let Some(c) = rd.read_u32() else {
            return false;
        };
        c
    } else {
        wcount as u32
    };
    if (count as usize) > rd.remaining() / 4 {
        return false;
    }
    out.reserve(count as usize);
    for _ in 0..count {
        let Some(s) = rd.read_string(false) else {
            out.clear();
            return false;
        };
        out.push(s);
    }
    true
}

/// Writes an exact MFC `CArchive::WriteCount` + `SerializeCString` string array.
pub(crate) fn write_string_array(wr: &mut PropWriter, items: &[String]) {
    if items.len() < 0xFFFF {
        wr.write_u16(items.len() as u16);
    } else {
        wr.write_u16(0xFFFF);
        wr.write_u32(items.len() as u32);
    }
    for s in items {
        wr.write_string(s);
    }
}

pub(crate) unsafe fn load_string_array_blob(
    target: &mut Vec<String>,
    data: *const u8,
    size: i32,
    require_at_least_one: bool,
) -> bool {
    let mut parsed = Vec::new();
    if !data.is_null() && size > 0 {
        let mut rd = PropReader::from_raw(data, size);
        if !read_string_array(&mut rd, &mut parsed) || !rd.is_ok() {
            return false;
        }
    }
    if require_at_least_one && parsed.is_empty() {
        parsed.push(String::new());
    }
    *target = parsed;
    true
}

pub(crate) fn save_string_array_blob(
    items: &[String],
    cache: &mut Vec<u8>,
    out: &mut UnitPropertyValue,
) -> Bool {
    let mut wr = PropWriter::new();
    write_string_array(&mut wr, items);
    *cache = wr.bytes().to_vec();
    out.data = UnitPropertyBinary {
        data: if cache.is_empty() {
            ptr::null_mut()
        } else {
            cache.as_mut_ptr()
        },
        data_size: cache.len() as i32,
    };
    1
}

pub(crate) unsafe fn apply_lang_cnv_string_array(
    items: &mut [String],
    fn_cnv: Option<PfnCnv>,
    param: isize,
) {
    for s in items.iter_mut() {
        ui_common::apply_lang_cnv_string(s, fn_cnv, param);
    }
}

/// Exact `CPIListBox v1..v3` wire layout (`krnl2.cpp:4127-4174`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct ListBoxProps {
    pub border: i32,
    pub sorted: i32,
    pub scroll_mode: i32, // 多列
    pub line_spacing: i32,
    pub foreground: u32,
    pub background: u32,
    pub multi_select: i32,
    pub current: i32,
    pub font: Vec<u8>,
    pub item_values: Vec<u8>,
    pub items: Vec<String>,
    pub source: String,
    pub column: String,
    pub remove_duplicates: i32,
}

impl Default for ListBoxProps {
    fn default() -> Self {
        Self {
            border: 1,
            sorted: 0,
            scroll_mode: 0,
            line_spacing: 1,
            foreground: 0,
            background: 0x00FF_FFFF,
            multi_select: 0,
            current: -1,
            font: Vec::new(),
            item_values: Vec::new(),
            items: Vec::new(),
            source: String::new(),
            column: String::new(),
            remove_duplicates: 0,
        }
    }
}

impl ListBoxProps {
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
            self.border = v;
        }
        if let Some(v) = rd.read_i32() {
            self.sorted = v;
        }
        if let Some(v) = rd.read_i32() {
            self.scroll_mode = v;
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
            self.multi_select = v;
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
        wr.write_i32(self.border);
        wr.write_i32(self.sorted);
        wr.write_i32(self.scroll_mode);
        wr.write_i32(self.line_spacing);
        wr.write_u32(self.foreground);
        wr.write_u32(self.background);
        wr.write_i32(self.multi_select);
        wr.write_i32(self.current);
        wr.write_blob(&self.font);
        wr.write_blob(&self.item_values);
        write_string_array(wr, &self.items);
        wr.write_string(&self.source);
        wr.write_string(&self.column);
        wr.write_i32(self.remove_duplicates);
    }
}
