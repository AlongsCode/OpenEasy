//! Exact `CPIPrinter v1` wire format (`PrinterProps`).

use crate::runtime::ui_common::{PropReader, PropWriter, CLR_DEFAULT};

pub(super) fn cstr_bytes_with_nul(s: &str) -> Vec<u8> {
    let mut v = Vec::with_capacity(s.len() + 1);
    v.extend_from_slice(s.as_bytes());
    v.push(0);
    v
}

#[derive(Clone, Debug)]
pub(super) struct PrinterProps {
    pub(super) unit: i32,
    pub(super) pen_style: i32,
    pub(super) draw_rop2: i32,
    pub(super) pen_width: i32,
    pub(super) pen_color: u32,
    pub(super) brush_style: i32,
    pub(super) brush_color: u32,
    pub(super) text_color: u32,
    pub(super) text_back_color: u32,
    pub(super) font: Vec<u8>,
    pub(super) title: String,
    pub(super) print_copies: i32,
    pub(super) collate: i32,
    pub(super) min_page: i32,
    pub(super) max_page: i32,
    pub(super) from_page: i32,
    pub(super) to_page: i32,
    pub(super) print_sel: i32,
    pub(super) left_space: i32,
    pub(super) top_space: i32,
    pub(super) right_space: i32,
    pub(super) bottom_space: i32,
    // Runtime-only status fields (not serialized in v1)
    pub(super) page: i32,
    pub(super) copies: i32,
    pub(super) abort: i32,
}

impl Default for PrinterProps {
    fn default() -> Self {
        Self {
            unit: 1,
            pen_style: 1,
            draw_rop2: 12,
            pen_width: 0,
            pen_color: 0,
            brush_style: 1,
            brush_color: 0x00FF_FFFF,
            text_color: 0,
            text_back_color: CLR_DEFAULT,
            font: Vec::new(),
            title: String::new(),
            print_copies: 1,
            collate: 0,
            min_page: -1,
            max_page: -1,
            from_page: 1,
            to_page: -1,
            print_sel: -1,
            left_space: 0,
            top_space: 0,
            right_space: 0,
            bottom_space: 0,
            page: 1,
            copies: 1,
            abort: 0,
        }
    }
}

impl PrinterProps {
    pub(super) fn reset(&mut self) {
        *self = Self::default();
    }

    pub(super) fn load(&mut self, data: *const u8, size: i32) -> bool {
        self.reset();
        if data.is_null() || size <= 0 {
            return true;
        }
        let slice = unsafe { core::slice::from_raw_parts(data, size as usize) };
        let mut rd = PropReader::new(slice);
        let Some(ver) = rd.read_u32() else {
            self.reset();
            return false;
        };
        if ver > 1 {
            self.reset();
            return false;
        }
        let ok = (|| -> Option<()> {
            self.unit = rd.read_i32()?;
            self.pen_style = rd.read_i32()?;
            self.draw_rop2 = rd.read_i32()?;
            self.pen_width = rd.read_i32()?;
            self.pen_color = rd.read_u32()?;
            self.brush_style = rd.read_i32()?;
            self.brush_color = rd.read_u32()?;
            self.text_color = rd.read_u32()?;
            self.text_back_color = rd.read_u32()?;
            self.left_space = rd.read_i32()?;
            self.top_space = rd.read_i32()?;
            self.right_space = rd.read_i32()?;
            self.bottom_space = rd.read_i32()?;
            self.print_copies = rd.read_i32()?;
            self.collate = rd.read_i32()?;
            self.min_page = rd.read_i32()?;
            self.max_page = rd.read_i32()?;
            self.from_page = rd.read_i32()?;
            self.to_page = rd.read_i32()?;
            self.print_sel = rd.read_i32()?;
            self.title = rd.read_string(false)?;
            self.font = rd.read_blob()?;
            Some(())
        })()
        .is_some();
        if !ok {
            self.reset();
            return false;
        }
        true
    }

    pub(super) fn save(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.unit);
        wr.write_i32(self.pen_style);
        wr.write_i32(self.draw_rop2);
        wr.write_i32(self.pen_width);
        wr.write_u32(self.pen_color);
        wr.write_i32(self.brush_style);
        wr.write_u32(self.brush_color);
        wr.write_u32(self.text_color);
        wr.write_u32(self.text_back_color);
        wr.write_i32(self.left_space);
        wr.write_i32(self.top_space);
        wr.write_i32(self.right_space);
        wr.write_i32(self.bottom_space);
        wr.write_i32(self.print_copies);
        wr.write_i32(self.collate);
        wr.write_i32(self.min_page);
        wr.write_i32(self.max_page);
        wr.write_i32(self.from_page);
        wr.write_i32(self.to_page);
        wr.write_i32(self.print_sel);
        wr.write_string(&self.title);
        wr.write_blob(&self.font);
    }
}
