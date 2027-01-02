//! Full in-memory spreadsheet provider (used by `NProvider` and `Grid` design preview).

use super::super::{
    format_input_text, Cell, CELL_BIN_DATA, CELL_PIC_DATA, CELL_PIC_FILE, CELL_TEXT, CLR_DEFAULT,
    CMB_BOTTOM, CMB_LEFT, CMB_RIGHT, CMB_TOP, DEFAULT_COL_WIDTH, DEFAULT_EXTRA, DEFAULT_FONT_SIZE,
    DEFAULT_ROW_HEIGHT, LINE_BOTTOM, LINE_DIAG_MASK, LINE_HORZ, LINE_LEFT, LINE_RIGHT, LINE_TOP,
    LINE_VERT,
};
use super::{DataProvider, ProviderBase};

pub(crate) struct NormalProvider {
    pub(in super::super) base: ProviderBase,
    pub(in super::super) rows: i32,
    pub(in super::super) cols: i32,
    pub(in super::super) row_heights: Vec<i32>,
    pub(in super::super) cells: Vec<Cell>,
}

impl NormalProvider {
    pub fn new(init_rows: i32, init_cols: i32) -> Self {
        let mut p = Self {
            base: ProviderBase::default(),
            rows: 0,
            cols: 0,
            row_heights: Vec::new(),
            cells: Vec::new(),
        };
        p.init_size(init_rows, init_cols);
        p
    }

    #[inline]
    pub(in super::super) fn idx(&self, r: i32, c: i32) -> Option<usize> {
        if r < 0 || c < 0 || r >= self.rows || c >= self.cols {
            None
        } else {
            Some((r as usize) * (self.cols as usize) + (c as usize))
        }
    }

    #[inline]
    pub(in super::super) fn at(&self, r: i32, c: i32) -> Option<&Cell> {
        self.idx(r, c).map(|i| &self.cells[i])
    }

    #[inline]
    pub(in super::super) fn at_mut(&mut self, r: i32, c: i32) -> Option<&mut Cell> {
        self.idx(r, c).map(|i| &mut self.cells[i])
    }

    pub(in super::super) fn for_each_in<F: FnMut(&mut Cell)>(
        &mut self,
        r0: i32,
        c0: i32,
        nr: i32,
        nc: i32,
        mut f: F,
    ) {
        if r0 < 0 || c0 < 0 || nr <= 0 || nc <= 0 {
            return;
        }
        let r1 = r0.saturating_add(nr).min(self.rows);
        let c1 = c0.saturating_add(nc).min(self.cols);
        for r in r0..r1 {
            for c in c0..c1 {
                if let Some(cell) = self.at_mut(r, c) {
                    f(cell);
                }
            }
        }
    }

    pub(in super::super) fn modify_lines(
        &mut self,
        r0: i32,
        c0: i32,
        nr: i32,
        nc: i32,
        mask: i32,
        add: bool,
    ) {
        if r0 < 0 || c0 < 0 || nr <= 0 || nc <= 0 || r0 >= self.rows || c0 >= self.cols {
            return;
        }
        let r1 = r0.saturating_add(nr - 1).min(self.rows - 1);
        let c1 = c0.saturating_add(nc - 1).min(self.cols - 1);
        let cols = self.cols;
        let rows = self.rows;

        let apply_bit = |this: &mut Self, r: i32, c: i32, bit: i32| {
            if let Some(cell) = this.at_mut(r, c) {
                if add {
                    cell.line_flags |= bit;
                } else {
                    cell.line_flags &= !bit;
                }
            }
        };

        if (mask & LINE_LEFT) != 0 {
            for r in r0..=r1 {
                apply_bit(self, r, c0, LINE_LEFT);
                if c0 > 0 {
                    apply_bit(self, r, c0 - 1, LINE_RIGHT);
                }
            }
        }
        if (mask & LINE_RIGHT) != 0 {
            for r in r0..=r1 {
                apply_bit(self, r, c1, LINE_RIGHT);
                if c1 + 1 < cols {
                    apply_bit(self, r, c1 + 1, LINE_LEFT);
                }
            }
        }
        if (mask & LINE_TOP) != 0 {
            for c in c0..=c1 {
                apply_bit(self, r0, c, LINE_TOP);
                if r0 > 0 {
                    apply_bit(self, r0 - 1, c, LINE_BOTTOM);
                }
            }
        }
        if (mask & LINE_BOTTOM) != 0 {
            for c in c0..=c1 {
                apply_bit(self, r1, c, LINE_BOTTOM);
                if r1 + 1 < rows {
                    apply_bit(self, r1 + 1, c, LINE_TOP);
                }
            }
        }
        if (mask & LINE_HORZ) != 0 {
            for r in r0..r1 {
                for c in c0..=c1 {
                    apply_bit(self, r, c, LINE_BOTTOM);
                    apply_bit(self, r + 1, c, LINE_TOP);
                }
            }
        }
        if (mask & LINE_VERT) != 0 {
            for r in r0..=r1 {
                for c in c0..c1 {
                    apply_bit(self, r, c, LINE_RIGHT);
                    apply_bit(self, r, c + 1, LINE_LEFT);
                }
            }
        }
        let diag = mask & LINE_DIAG_MASK;
        if diag != 0 {
            for r in r0..=r1 {
                for c in c0..=c1 {
                    if let Some(cell) = self.at_mut(r, c) {
                        if add {
                            cell.line_flags = (cell.line_flags & !LINE_DIAG_MASK) | diag;
                        } else {
                            cell.line_flags &= !diag;
                        }
                    }
                }
            }
        }
    }
}

impl DataProvider for NormalProvider {
    fn snapshot_cell(&mut self, row: i32, col: i32) -> Cell {
        self.at(row, col).cloned().unwrap_or_default()
    }

    fn base(&self) -> &ProviderBase {
        &self.base
    }
    fn base_mut(&mut self) -> &mut ProviderBase {
        &mut self.base
    }

    fn get_row_count(&self) -> i32 {
        self.rows
    }
    fn get_col_count(&self) -> i32 {
        self.cols
    }

    fn set_fixed_row_count(&mut self, n: i32) {
        if n < 0 {
            let mut fr = self.base.fixed_rows;
            if fr > 0 && fr < self.rows {
                for c in 0..self.cols {
                    if self.has_cmb(fr - 1, c, 4) {
                        let (_, _, r1, _) = self.get_merge_bounds(fr - 1, c);
                        if r1 + 1 > fr {
                            fr = r1 + 1;
                        }
                    }
                }
                self.base.fixed_rows = fr;
            }
            return;
        }
        self.base.fixed_rows = n.clamp(0, self.rows);
    }

    fn set_fixed_col_count(&mut self, n: i32) {
        if n < 0 {
            let mut fc = self.base.fixed_cols;
            if fc > 0 && fc < self.cols {
                for r in 0..self.rows {
                    if self.has_cmb(r, fc - 1, 3) {
                        let (_, _, _, c1) = self.get_merge_bounds(r, fc - 1);
                        if c1 + 1 > fc {
                            fc = c1 + 1;
                        }
                    }
                }
                self.base.fixed_cols = fc;
            }
            return;
        }
        self.base.fixed_cols = n.clamp(0, self.cols);
    }

    fn get_row_height(&self, row: i32) -> i32 {
        if row >= 0 && row < self.rows {
            self.row_heights[row as usize]
        } else {
            DEFAULT_ROW_HEIGHT
        }
    }

    fn set_row_height(&mut self, row: i32, count: i32, height: i32) {
        let h = height.max(10);
        let end = row.saturating_add(count).min(self.rows);
        for r in row.max(0)..end {
            self.row_heights[r as usize] = h;
        }
    }

    fn get_type(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(CELL_TEXT, |x| x.cell_type)
    }
    fn set_type(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, t: i32) {
        let ct = if (CELL_TEXT..=CELL_BIN_DATA).contains(&t) {
            t
        } else {
            CELL_TEXT
        };
        self.for_each_in(r0, c0, nr, nc, |cell| cell.cell_type = ct);
    }

    fn get_text_color(&self, r: i32, c: i32) -> u32 {
        self.at(r, c).map_or(0, |x| x.text_color)
    }
    fn set_text_color(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, clr: u32) {
        self.for_each_in(r0, c0, nr, nc, |cell| cell.text_color = clr);
    }

    fn get_background(&self, r: i32, c: i32) -> u32 {
        self.at(r, c).map_or(CLR_DEFAULT, |x| x.back_color)
    }
    fn set_background(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, clr: u32) {
        self.for_each_in(r0, c0, nr, nc, |cell| cell.back_color = clr);
    }

    fn get_font_name(&self, r: i32, c: i32) -> String {
        self.at(r, c)
            .map_or_else(|| "宋体".to_owned(), |x| x.font_name.clone())
    }
    fn set_font_name(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, name: &str) {
        let s = if name.is_empty() { "宋体" } else { name };
        self.for_each_in(r0, c0, nr, nc, |cell| cell.font_name = s.to_owned());
    }

    fn get_font_size(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(DEFAULT_FONT_SIZE, |x| x.font_size)
    }
    fn set_font_size(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, sz: i32) {
        let v = if sz < 1 { DEFAULT_FONT_SIZE } else { sz };
        self.for_each_in(r0, c0, nr, nc, |cell| cell.font_size = v);
    }

    fn get_font_attr(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(0, |x| x.font_attr)
    }
    fn set_font_attr(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, attr: i32) {
        self.for_each_in(r0, c0, nr, nc, |cell| cell.font_attr = attr);
    }

    fn get_extra(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(DEFAULT_EXTRA, |x| x.extra)
    }
    fn set_extra(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, ex: i32) {
        let v = ex.max(0);
        self.for_each_in(r0, c0, nr, nc, |cell| cell.extra = v);
    }

    fn get_input_type(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(0, |x| x.input_type)
    }
    fn set_input_type(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, it: i32) {
        let v = if (0..=8).contains(&it) { it } else { 0 };
        self.for_each_in(r0, c0, nr, nc, |cell| cell.input_type = v);
    }

    fn get_align_mode(&self, r: i32, c: i32) -> i32 {
        self.at(r, c).map_or(1, |x| x.align_mode)
    }
    fn set_align_mode(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, am: i32) {
        let v = if (1..=14).contains(&am) { am } else { 1 };
        self.for_each_in(r0, c0, nr, nc, |cell| cell.align_mode = v);
    }

    fn get_pwd_mode(&self, r: i32, c: i32) -> bool {
        self.at(r, c).map_or(false, |x| x.pwd_mode)
    }
    fn set_pwd_mode(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, v: bool) {
        self.for_each_in(r0, c0, nr, nc, |cell| cell.pwd_mode = v);
    }

    fn get_read_only(&self, r: i32, c: i32) -> bool {
        self.at(r, c).map_or(false, |x| x.read_only)
    }
    fn set_read_only(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, v: bool) {
        self.for_each_in(r0, c0, nr, nc, |cell| cell.read_only = v);
    }

    fn get_text(&mut self, r: i32, c: i32) -> String {
        let (ar, ac, _, _) = self.get_merge_bounds(r, c);
        self.at(ar, ac).map_or_else(String::new, |x| x.text.clone())
    }

    fn set_text(&mut self, r: i32, c: i32, text: &str) -> bool {
        let (ar, ac, _, _) = self.get_merge_bounds(r, c);
        let Some(cell) = self.at_mut(ar, ac) else {
            return false;
        };
        if cell.cell_type != CELL_TEXT && cell.cell_type != CELL_PIC_FILE {
            return false;
        }
        cell.text = if cell.cell_type == CELL_TEXT && cell.input_type > 0 {
            format_input_text(text, cell.input_type)
        } else {
            text.to_owned()
        };
        true
    }

    fn get_data(&mut self, r: i32, c: i32) -> Vec<u8> {
        let (ar, ac, _, _) = self.get_merge_bounds(r, c);
        self.at(ar, ac).map_or_else(Vec::new, |x| x.data.clone())
    }

    fn set_data(&mut self, r: i32, c: i32, data: &[u8]) -> bool {
        let (ar, ac, _, _) = self.get_merge_bounds(r, c);
        let Some(cell) = self.at_mut(ar, ac) else {
            return false;
        };
        if cell.cell_type != CELL_PIC_DATA && cell.cell_type != CELL_BIN_DATA {
            return false;
        }
        cell.data.clear();
        cell.data.extend_from_slice(data);
        true
    }

    fn cmb(&mut self, r0: i32, c0: i32, nr: i32, nc: i32) {
        if r0 < 0 || c0 < 0 || nr <= 0 || nc <= 0 || r0 >= self.rows || c0 >= self.cols {
            return;
        }
        let r1 = r0.saturating_add(nr - 1).min(self.rows - 1);
        let c1 = c0.saturating_add(nc - 1).min(self.cols - 1);
        if r0 == r1 && c0 == c1 {
            return;
        }
        for r in r0..=r1 {
            for c in c0..=c1 {
                if self.at(r, c).is_some_and(|x| x.cmb_flags != 0) {
                    self.split(r, c);
                }
            }
        }
        for r in r0..=r1 {
            for c in c0..=c1 {
                let mut flg = 0u8;
                if c > c0 {
                    flg |= CMB_LEFT;
                }
                if r > r0 {
                    flg |= CMB_TOP;
                }
                if c < c1 {
                    flg |= CMB_RIGHT;
                }
                if r < r1 {
                    flg |= CMB_BOTTOM;
                }
                if let Some(cell) = self.at_mut(r, c) {
                    cell.cmb_flags = flg;
                    if r != r0 || c != c0 {
                        cell.text.clear();
                        cell.data.clear();
                    }
                }
            }
        }
    }

    fn split(&mut self, row: i32, col: i32) {
        if row < 0 || col < 0 || row >= self.rows || col >= self.cols {
            return;
        }
        let (r0, c0, r1, c1) = self.get_merge_bounds(row, col);
        for r in r0..=r1 {
            for c in c0..=c1 {
                if let Some(cell) = self.at_mut(r, c) {
                    cell.cmb_flags = 0;
                }
            }
        }
    }

    fn has_cmb(&self, row: i32, col: i32, dir: i32) -> bool {
        if !(1..=4).contains(&dir) {
            return false;
        }
        self.at(row, col)
            .is_some_and(|cell| (cell.cmb_flags & (1u8 << (dir - 1))) != 0)
    }

    fn add_line(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, line_type: i32) {
        self.modify_lines(r0, c0, nr, nc, line_type, true);
    }

    fn remove_line(&mut self, r0: i32, c0: i32, nr: i32, nc: i32, line_type: i32) {
        self.modify_lines(r0, c0, nr, nc, line_type, false);
    }

    fn has_line(&self, row: i32, col: i32, line_type: i32) -> bool {
        if line_type == 0 {
            return false;
        }
        self.at(row, col)
            .is_some_and(|cell| (cell.line_flags & line_type) == line_type)
    }

    fn init_size(&mut self, rows: i32, cols: i32) -> bool {
        if !(0..=1_000_000).contains(&rows) || !(0..=10_000).contains(&cols) {
            return false;
        }
        self.rows = rows;
        self.cols = cols;
        self.row_heights = vec![DEFAULT_ROW_HEIGHT; rows as usize];
        self.base.col_widths = vec![DEFAULT_COL_WIDTH; cols as usize];
        let total = (rows as usize).saturating_mul(cols as usize);
        self.cells = vec![self.base.init_template.clone(); total];
        self.base.fixed_rows = self.base.fixed_rows.min(self.rows);
        self.base.fixed_cols = self.base.fixed_cols.min(self.cols);
        true
    }

    fn insert_row(&mut self, mut row: i32, count: i32) -> bool {
        if count <= 0 {
            return false;
        }
        row = row.clamp(0, self.rows);
        if row > 0 && row < self.rows {
            for c in 0..self.cols {
                if self.has_cmb(row, c, 2) {
                    self.split(row, c);
                }
            }
        }
        let r_idx = row as usize;
        let cnt = count as usize;
        self.row_heights
            .splice(r_idx..r_idx, core::iter::repeat_n(DEFAULT_ROW_HEIGHT, cnt));
        let cell_pos = r_idx * (self.cols as usize);
        let tpl = self.base.init_template.clone();
        self.cells.splice(
            cell_pos..cell_pos,
            core::iter::repeat_n(tpl, cnt * (self.cols as usize)),
        );
        self.rows += count;
        true
    }

    fn remove_row(&mut self, row: i32, count: i32) -> bool {
        if count <= 0 || row < 0 || row >= self.rows {
            return false;
        }
        let del = count.min(self.rows - row);
        for r in row..(row + del) {
            for c in 0..self.cols {
                if self.at(r, c).is_some_and(|x| x.cmb_flags != 0) {
                    self.split(r, c);
                }
            }
        }
        let r0 = row as usize;
        let d = del as usize;
        self.row_heights.drain(r0..(r0 + d));
        let cols = self.cols as usize;
        self.cells.drain((r0 * cols)..((r0 + d) * cols));
        self.rows -= del;
        self.base.fixed_rows = self.base.fixed_rows.min(self.rows);
        true
    }

    fn insert_col(&mut self, mut col: i32, count: i32) -> bool {
        if count <= 0 {
            return false;
        }
        col = col.clamp(0, self.cols);
        if col > 0 && col < self.cols {
            for r in 0..self.rows {
                if self.has_cmb(r, col, 1) {
                    self.split(r, col);
                }
            }
        }
        let old_cols = self.cols as usize;
        let new_cols = (self.cols + count) as usize;
        let c_idx = col as usize;
        let cnt = count as usize;
        let mut next = vec![self.base.init_template.clone(); (self.rows as usize) * new_cols];
        for r in 0..(self.rows as usize) {
            for c in 0..c_idx {
                next[r * new_cols + c] = core::mem::take(&mut self.cells[r * old_cols + c]);
            }
            for c in c_idx..old_cols {
                next[r * new_cols + c + cnt] = core::mem::take(&mut self.cells[r * old_cols + c]);
            }
        }
        self.cells = next;
        self.base
            .col_widths
            .splice(c_idx..c_idx, core::iter::repeat_n(DEFAULT_COL_WIDTH, cnt));
        self.cols += count;
        true
    }

    fn remove_col(&mut self, col: i32, count: i32) -> bool {
        if count <= 0 || col < 0 || col >= self.cols {
            return false;
        }
        let del = count.min(self.cols - col);
        for r in 0..self.rows {
            for c in col..(col + del) {
                if self.at(r, c).is_some_and(|x| x.cmb_flags != 0) {
                    self.split(r, c);
                }
            }
        }
        let old_cols = self.cols as usize;
        let new_cols = (self.cols - del) as usize;
        let c_idx = col as usize;
        let d = del as usize;
        let mut next = vec![Cell::default(); (self.rows as usize) * new_cols];
        for r in 0..(self.rows as usize) {
            for c in 0..c_idx {
                next[r * new_cols + c] = core::mem::take(&mut self.cells[r * old_cols + c]);
            }
            for c in (c_idx + d)..old_cols {
                next[r * new_cols + (c - d)] = core::mem::take(&mut self.cells[r * old_cols + c]);
            }
        }
        self.cells = next;
        self.base.col_widths.drain(c_idx..(c_idx + d));
        self.cols -= del;
        self.base.fixed_cols = self.base.fixed_cols.min(self.cols);
        true
    }

    fn apply_cell_snapshot(&mut self, row: i32, col: i32, src: &Cell) {
        if let Some(cell) = self.at_mut(row, col) {
            *cell = src.clone();
        }
    }
}
