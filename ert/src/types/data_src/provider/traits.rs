//! `ProviderBase` metadata and `DataProvider` trait (0-based row/col interface).

use super::super::{
    grd, Cell, PrintInfo, PropReader, PropWriter, CELL_PIC_FILE, CELL_TEXT, CLR_DEFAULT,
    CMB_BOTTOM, CMB_LEFT, CMB_RIGHT, CMB_TOP, DEFAULT_COL_WIDTH, DEFAULT_EXTRA, DEFAULT_FONT_SIZE,
    DEFAULT_ROW_HEIGHT, LINE_BOTTOM, LINE_CROSS, LINE_DOUBLE_SLASH, LINE_LEFT, LINE_RIGHT,
    LINE_SLASH, LINE_TOP, MAGIC_CELLS,
};

#[derive(Clone, Debug, Default)]
pub(crate) struct ProviderBase {
    pub fixed_rows: i32,
    pub fixed_cols: i32,
    pub col_widths: Vec<i32>,
    pub init_template: Cell,
    pub print_info: PrintInfo,
}

pub(crate) trait DataProvider: Send {
    fn base(&self) -> &ProviderBase;
    fn base_mut(&mut self) -> &mut ProviderBase;

    fn get_row_count(&self) -> i32;
    fn get_col_count(&self) -> i32;

    fn get_fixed_row_count(&self) -> i32 {
        self.base().fixed_rows
    }
    fn set_fixed_row_count(&mut self, n: i32) {
        let rows = self.get_row_count();
        self.base_mut().fixed_rows = n.clamp(0, rows);
    }

    fn get_fixed_col_count(&self) -> i32 {
        self.base().fixed_cols
    }
    fn set_fixed_col_count(&mut self, n: i32) {
        let cols = self.get_col_count();
        self.base_mut().fixed_cols = n.clamp(0, cols);
    }

    fn get_row_height(&self, _row: i32) -> i32 {
        DEFAULT_ROW_HEIGHT
    }
    fn set_row_height(&mut self, _row: i32, _count: i32, _height: i32) {}

    fn get_col_width(&self, col: i32) -> i32 {
        if col >= 0 {
            if let Some(&w) = self.base().col_widths.get(col as usize) {
                return w;
            }
        }
        DEFAULT_COL_WIDTH
    }
    fn set_col_width(&mut self, col: i32, count: i32, width: i32) {
        let w = width.max(10);
        let total = self.get_col_count().max(0) as usize;
        let cw = &mut self.base_mut().col_widths;
        if cw.len() < total {
            cw.resize(total, DEFAULT_COL_WIDTH);
        }
        let end = col.saturating_add(count).min(total as i32);
        for c in col.max(0)..end {
            cw[c as usize] = w;
        }
    }

    fn get_type(&self, _row: i32, _col: i32) -> i32 {
        CELL_TEXT
    }
    fn set_type(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _t: i32) {}

    fn get_text_color(&self, _r: i32, _c: i32) -> u32 {
        0
    }
    fn set_text_color(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _clr: u32) {}

    fn get_background(&self, row: i32, _col: i32) -> u32 {
        if row < self.get_fixed_row_count() {
            0x00E0_E0E0
        } else {
            CLR_DEFAULT
        }
    }
    fn set_background(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _clr: u32) {}

    fn get_font_name(&self, _r: i32, _c: i32) -> String {
        "宋体".to_owned()
    }
    fn set_font_name(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _name: &str) {}

    fn get_font_size(&self, _r: i32, _c: i32) -> i32 {
        DEFAULT_FONT_SIZE
    }
    fn set_font_size(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _sz: i32) {}

    fn get_font_attr(&self, _r: i32, _c: i32) -> i32 {
        0
    }
    fn set_font_attr(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _attr: i32) {}

    fn get_extra(&self, _r: i32, _c: i32) -> i32 {
        DEFAULT_EXTRA
    }
    fn set_extra(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _ex: i32) {}

    fn get_input_type(&self, _r: i32, _c: i32) -> i32 {
        0
    }
    fn set_input_type(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _it: i32) {}

    fn get_align_mode(&self, _r: i32, _c: i32) -> i32 {
        1
    }
    fn set_align_mode(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _am: i32) {}

    fn get_pwd_mode(&self, _r: i32, _c: i32) -> bool {
        false
    }
    fn set_pwd_mode(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _v: bool) {}

    fn get_read_only(&self, row: i32, _col: i32) -> bool {
        row < self.get_fixed_row_count()
    }
    fn set_read_only(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _v: bool) {}

    fn get_text(&mut self, row: i32, col: i32) -> String;
    fn set_text(&mut self, row: i32, col: i32, text: &str) -> bool;

    fn get_data(&mut self, _row: i32, _col: i32) -> Vec<u8> {
        Vec::new()
    }
    fn set_data(&mut self, _row: i32, _col: i32, _data: &[u8]) -> bool {
        false
    }

    fn cmb(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32) {}
    fn split(&mut self, _row: i32, _col: i32) {}
    fn has_cmb(&self, _row: i32, _col: i32, _dir: i32) -> bool {
        false
    }

    fn add_line(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _line_type: i32) {}
    fn remove_line(&mut self, _r0: i32, _c0: i32, _nr: i32, _nc: i32, _line_type: i32) {}
    fn has_line(&self, _row: i32, _col: i32, _line_type: i32) -> bool {
        false
    }

    fn empty_cells(&mut self, row: i32, col: i32, rows: i32, cols: i32) {
        let mr = self.get_row_count();
        let mc = self.get_col_count();
        let r_end = row.saturating_add(rows).min(mr);
        let c_end = col.saturating_add(cols).min(mc);
        for r in row.max(0)..r_end {
            for c in col.max(0)..c_end {
                let t = self.get_type(r, c);
                if t == CELL_TEXT || t == CELL_PIC_FILE {
                    let _ = self.set_text(r, c, "");
                } else {
                    let _ = self.set_data(r, c, &[]);
                }
            }
        }
    }

    fn set_init_data(&mut self, tpl: Cell) {
        self.base_mut().init_template = tpl;
    }

    fn init_size(&mut self, rows: i32, cols: i32) -> bool;
    fn insert_row(&mut self, row: i32, count: i32) -> bool;
    fn append_row(&mut self, count: i32) -> bool {
        let end = self.get_row_count();
        self.insert_row(end, count)
    }
    fn remove_row(&mut self, row: i32, count: i32) -> bool;
    fn insert_col(&mut self, _col: i32, _count: i32) -> bool {
        false
    }
    fn remove_col(&mut self, _col: i32, _count: i32) -> bool {
        false
    }

    fn get_merge_bounds(&self, row: i32, col: i32) -> (i32, i32, i32, i32) {
        let mr = self.get_row_count();
        let mc = self.get_col_count();
        if row < 0 || col < 0 || row >= mr || col >= mc {
            return (row, col, row, col);
        }
        let mut r0 = row;
        let mut c0 = col;
        while c0 > 0 && self.has_cmb(r0, c0, 1) {
            c0 -= 1;
        }
        while r0 > 0 && self.has_cmb(r0, c0, 2) {
            r0 -= 1;
        }
        let mut r1 = r0;
        let mut c1 = c0;
        while c1 + 1 < mc && self.has_cmb(r0, c1, 3) {
            c1 += 1;
        }
        while r1 + 1 < mr && self.has_cmb(r1, c0, 4) {
            r1 += 1;
        }
        (r0, c0, r1, c1)
    }

    fn snapshot_cell(&mut self, row: i32, col: i32) -> Cell {
        let mut c = Cell {
            cell_type: self.get_type(row, col),
            text_color: self.get_text_color(row, col),
            back_color: self.get_background(row, col),
            font_name: self.get_font_name(row, col),
            font_size: self.get_font_size(row, col),
            font_attr: self.get_font_attr(row, col),
            extra: self.get_extra(row, col),
            align_mode: self.get_align_mode(row, col),
            input_type: self.get_input_type(row, col),
            pwd_mode: self.get_pwd_mode(row, col),
            read_only: self.get_read_only(row, col),
            line_flags: 0,
            cmb_flags: 0,
            text: String::new(),
            data: Vec::new(),
        };
        let mut lf = 0;
        for bit in [
            LINE_LEFT,
            LINE_TOP,
            LINE_RIGHT,
            LINE_BOTTOM,
            LINE_SLASH,
            LINE_DOUBLE_SLASH,
            LINE_CROSS,
        ] {
            if self.has_line(row, col, bit) {
                lf |= bit;
            }
        }
        c.line_flags = lf;
        let mut cf = 0u8;
        for d in 1..=4 {
            if self.has_cmb(row, col, d) {
                cf |= 1u8 << (d - 1);
            }
        }
        c.cmb_flags = cf;
        if c.cell_type == CELL_TEXT || c.cell_type == CELL_PIC_FILE {
            c.text = self.get_text(row, col);
        } else {
            c.data = self.get_data(row, col);
        }
        c
    }

    fn apply_cell_snapshot(&mut self, row: i32, col: i32, src: &Cell) {
        self.set_type(row, col, 1, 1, src.cell_type);
        self.set_text_color(row, col, 1, 1, src.text_color);
        self.set_background(row, col, 1, 1, src.back_color);
        self.set_font_name(row, col, 1, 1, &src.font_name);
        self.set_font_size(row, col, 1, 1, src.font_size);
        self.set_font_attr(row, col, 1, 1, src.font_attr);
        self.set_extra(row, col, 1, 1, src.extra);
        self.set_align_mode(row, col, 1, 1, src.align_mode);
        self.set_input_type(row, col, 1, 1, src.input_type);
        self.set_pwd_mode(row, col, 1, 1, src.pwd_mode);
        self.set_read_only(row, col, 1, 1, src.read_only);
        if src.cell_type == CELL_TEXT || src.cell_type == CELL_PIC_FILE {
            let _ = self.set_text(row, col, &src.text);
        } else {
            let _ = self.set_data(row, col, &src.data);
        }
    }

    fn save_ds(&mut self) -> Vec<u8> {
        let mut wr = PropWriter::new();
        let rows = self.get_row_count();
        let cols = self.get_col_count();
        grd::write_header(
            &mut wr,
            &self.base().print_info,
            self.get_fixed_row_count(),
            self.get_fixed_col_count(),
            rows as usize,
            cols as usize,
        );
        for r in 0..rows {
            wr.write_i32(self.get_row_height(r));
        }
        for c in 0..cols {
            wr.write_i32(self.get_col_width(c));
        }
        for r in 0..rows {
            for c in 0..cols {
                self.snapshot_cell(r, c).write(&mut wr);
            }
        }
        wr.into_bytes()
    }

    fn load_ds(&mut self, bytes: &[u8]) -> bool {
        let Some(archive) = grd::Table::read(bytes) else {
            return false;
        };
        archive.apply(self)
    }

    fn save_cells(&mut self, r0: i32, c0: i32, rows: i32, cols: i32) -> Vec<u8> {
        let mr = self.get_row_count();
        let mc = self.get_col_count();
        if r0 < 0 || c0 < 0 || rows <= 0 || cols <= 0 || r0 >= mr || c0 >= mc {
            return Vec::new();
        }
        let rr = rows.min(mr - r0);
        let cc = cols.min(mc - c0);
        let mut wr = PropWriter::new();
        wr.write_u32(MAGIC_CELLS);
        wr.write_u32(1);
        wr.write_i32(rr);
        wr.write_i32(cc);
        for r in 0..rr {
            wr.write_i32(self.get_row_height(r0 + r));
        }
        for c in 0..cc {
            wr.write_i32(self.get_col_width(c0 + c));
        }
        for r in 0..rr {
            for c in 0..cc {
                let mut cell = self.snapshot_cell(r0 + r, c0 + c);
                if c == 0 {
                    cell.cmb_flags &= !CMB_LEFT;
                }
                if r == 0 {
                    cell.cmb_flags &= !CMB_TOP;
                }
                if c == cc - 1 {
                    cell.cmb_flags &= !CMB_RIGHT;
                }
                if r == rr - 1 {
                    cell.cmb_flags &= !CMB_BOTTOM;
                }
                cell.write(&mut wr);
            }
        }
        wr.into_bytes()
    }

    fn load_cells(
        &mut self,
        r0: i32,
        c0: i32,
        bytes: &[u8],
        auto_extend: bool,
    ) -> Option<(bool, i32, i32)> {
        if r0 < 0 || c0 < 0 || bytes.len() < 8 {
            return None;
        }
        let mut rd = PropReader::new(bytes);
        if rd.read_u32() != Some(MAGIC_CELLS) {
            return None;
        }
        let ver = rd.read_u32()?;
        if ver > 1 {
            return None;
        }
        let mut rows = rd.read_i32()?;
        let mut cols = rd.read_i32()?;
        if !rd.is_ok() || rows <= 0 || cols <= 0 || rows > 100_000 || cols > 10_000 {
            return None;
        }
        for _ in 0..rows {
            rd.read_i32()?;
        }
        let orig_cols = cols as usize;
        for _ in 0..cols {
            rd.read_i32()?;
        }
        let total = (rows as usize).saturating_mul(cols as usize);
        let mut loaded = Vec::with_capacity(total);
        for _ in 0..total {
            let mut cell = Cell::default();
            if !cell.read(&mut rd) {
                return None;
            }
            loaded.push(cell);
        }

        let mut extended = false;
        if r0 + rows > self.get_row_count() {
            if !auto_extend {
                rows = (self.get_row_count() - r0).max(0);
            } else {
                let need = (r0 + rows) - self.get_row_count();
                if self.append_row(need) {
                    extended = true;
                } else {
                    rows = (self.get_row_count() - r0).max(0);
                }
            }
        }
        if c0 + cols > self.get_col_count() {
            if !auto_extend {
                cols = (self.get_col_count() - c0).max(0);
            } else {
                let need = (c0 + cols) - self.get_col_count();
                let end_col = self.get_col_count();
                if self.insert_col(end_col, need) {
                    extended = true;
                } else {
                    cols = (self.get_col_count() - c0).max(0);
                }
            }
        }
        if rows <= 0 || cols <= 0 {
            return None;
        }

        for r in 0..rows {
            for c in 0..cols {
                let idx = (r as usize) * orig_cols + (c as usize);
                self.apply_cell_snapshot(r0 + r, c0 + c, &loaded[idx]);
            }
        }
        Some((extended, rows, cols))
    }
}
