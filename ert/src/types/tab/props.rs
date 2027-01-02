use core::ptr;

use edk::abi::{Bool, UnitPropertyBinary, UnitPropertyValue};

use crate::runtime::ui_common::{
    ensure_window_class_registered, w32, PropReader, PropWriter, CLR_DEFAULT,
};

use super::tab_w32;

// Exact `CPITab` v1..v3 & MFC `CArchive` `SerializeCStringArray` Helpers

fn read_string_array(rd: &mut PropReader<'_>) -> Option<Vec<String>> {
    let wcount = rd.read_u16()?;
    let count = if wcount == 0xFFFF {
        rd.read_u32()?
    } else {
        wcount as u32
    };
    if (count as usize) > rd.remaining() / 4 {
        return None;
    }
    let mut out = Vec::with_capacity(count as usize);
    for _ in 0..count {
        out.push(rd.read_string(false)?);
    }
    Some(out)
}

pub(super) fn write_string_array(wr: &mut PropWriter, items: &[String]) {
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

pub(super) unsafe fn load_string_array_blob(
    target: &mut Vec<String>,
    data: *const u8,
    size: i32,
    require_at_least_one: bool,
) -> bool {
    let mut parsed = if !data.is_null() && size > 0 {
        let mut rd = PropReader::from_raw(data, size);
        match read_string_array(&mut rd) {
            Some(v) if rd.is_ok() => v,
            _ => return false,
        }
    } else {
        Vec::new()
    };
    if require_at_least_one && parsed.is_empty() {
        parsed.push(String::new());
    }
    *target = parsed;
    true
}

pub(super) unsafe fn save_string_array_blob(
    items: &[String],
    cache: &mut Vec<u8>,
    out: &mut UnitPropertyValue,
) -> Bool {
    let mut wr = PropWriter::new();
    write_string_array(&mut wr, items);
    *cache = wr.into_bytes();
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

#[derive(Clone, Debug, PartialEq, Eq)]
pub(super) struct TabProps {
    pub(super) direction: i32, // 0=上, 1=下, 2=左, 3=右
    pub(super) multiline: i32,
    pub(super) current: i32,
    pub(super) hidden: i32,
    pub(super) fill_background: i32,
    pub(super) background: u32,
    pub(super) font: Vec<u8>,
    pub(super) captions: Vec<String>,
}

impl Default for TabProps {
    fn default() -> Self {
        Self {
            direction: 0,
            multiline: 0,
            current: 0,
            hidden: 0,
            fill_background: 1,
            background: CLR_DEFAULT,
            font: Vec::new(),
            captions: vec![String::new()],
        }
    }
}

impl TabProps {
    pub(super) fn reset(&mut self) {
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
        if version > 3 {
            self.reset();
            return false;
        }
        if let Some(v) = rd.read_i32() {
            self.direction = v;
        }
        if let Some(v) = rd.read_i32() {
            self.multiline = v;
        }
        if let Some(v) = rd.read_i32() {
            self.current = v;
        }
        if version >= 2 {
            if let Some(v) = rd.read_i32() {
                self.hidden = v;
            }
        }
        if version >= 3 {
            if let Some(v) = rd.read_i32() {
                self.fill_background = v;
            }
            if let Some(v) = rd.read_u32() {
                self.background = v;
            }
        } else {
            self.fill_background = 0;
        }
        if let Some(b) = rd.read_blob() {
            self.font = b;
        }
        match read_string_array(&mut rd) {
            Some(mut caps) if rd.is_ok() => {
                if caps.is_empty() {
                    caps.push(String::new());
                }
                self.captions = caps;
                true
            }
            _ => {
                self.reset();
                false
            }
        }
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(3);
        wr.write_i32(self.direction);
        wr.write_i32(self.multiline);
        wr.write_i32(self.current);
        wr.write_i32(self.hidden);
        wr.write_i32(self.fill_background);
        wr.write_u32(self.background);
        wr.write_blob(&self.font);
        write_string_array(wr, &self.captions);
    }
}

#[inline]
pub(super) fn tab_direction_style(dir: i32) -> u32 {
    match dir {
        1 => tab_w32::TCS_BOTTOM,
        2 => tab_w32::TCS_VERTICAL,
        3 => tab_w32::TCS_VERTICAL | tab_w32::TCS_RIGHT,
        _ => 0,
    }
}

pub(super) fn ensure_hidden_tab_class() -> bool {
    let cls_style = w32::CS_HREDRAW | w32::CS_VREDRAW | w32::CS_DBLCLKS;
    let null_brush = unsafe { w32::GetStockObject(w32::NULL_BRUSH) };
    ensure_window_class_registered("_EL_HiddenTab", cls_style, null_brush)
}
