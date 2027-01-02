//! EDB-backed `DataProvider` implementation for `DBProvider`.

use crate::runtime::datetime;
use crate::runtime::edb;
use crate::types::data_src::{
    self, DataProvider, ProviderBase, CELL_BIN_DATA, CELL_PIC_DATA, CELL_TEXT, DEFAULT_COL_WIDTH,
};

pub(super) struct DbProviderBackend {
    base: ProviderBase,
    db: edb::Database,
    bin_mode: i32,
    visible_fields: Vec<usize>,
    active_records: Vec<i32>,
}

impl DbProviderBackend {
    pub(super) fn new() -> Self {
        let mut base = ProviderBase::default();
        base.fixed_rows = 1;
        Self {
            base,
            db: edb::Database::default(),
            bin_mode: 0,
            visible_fields: Vec::new(),
            active_records: Vec::new(),
        }
    }

    pub(super) fn open(&mut self, db_file: &str, password: &str, bin_mode: i32) -> bool {
        self.close();
        self.bin_mode = bin_mode.clamp(0, 2);
        if db_file.is_empty() {
            return false;
        }
        let st = self.db.open(db_file, password, false, 0, "", &[]);
        if st != 0 && (st == -78 || self.db.open(db_file, password, true, 0, "", &[]) != 0) {
            return false;
        }
        self.rebuild_maps();
        true
    }

    pub(super) fn set_bin_mode(&mut self, bin_mode: i32) {
        self.bin_mode = bin_mode.clamp(0, 2);
        if self.db.is_open() {
            self.rebuild_maps();
        }
    }

    fn close(&mut self) {
        self.db.close();
        self.visible_fields.clear();
        self.active_records.clear();
        self.base.fixed_rows = 0;
    }

    fn rebuild_maps(&mut self) {
        self.visible_fields.clear();
        self.active_records.clear();
        if !self.db.is_open() {
            self.base.fixed_rows = 0;
            return;
        }
        let fc = self.db.field_count();
        for i in 0..fc {
            let Some(fi) = self.db.get_field(i) else {
                continue;
            };
            if fi.field_type == 11 && self.bin_mode == 0 {
                continue;
            }
            self.visible_fields.push(i);
        }
        self.base.col_widths = vec![DEFAULT_COL_WIDTH; self.visible_fields.len()];
        let rc = self.db.record_count();
        for r in 0..rc {
            if let Ok(leader) = self.db.read_leader(r) {
                if leader >= 0 {
                    self.active_records.push(r);
                }
            }
        }
        self.base.fixed_rows = if self.visible_fields.is_empty() { 0 } else { 1 };
    }

    fn field_idx_for_col(&self, col: i32) -> Option<usize> {
        if col < 0 {
            return None;
        }
        self.visible_fields.get(col as usize).copied()
    }

    fn physical_rec_for_row(&self, row: i32) -> Option<i32> {
        if row <= 0 {
            return None;
        }
        self.active_records.get((row - 1) as usize).copied()
    }
}

fn parse_i64_loose(s: &str) -> i64 {
    let t = s.trim_start();
    let bytes = t.as_bytes();
    let mut i = 0usize;
    if i < bytes.len() && (bytes[i] == b'+' || bytes[i] == b'-') {
        i += 1;
    }
    let start = i;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        i += 1;
    }
    if i == start {
        return 0;
    }
    t[..i].parse::<i64>().unwrap_or(0)
}

fn parse_f64_loose(s: &str) -> f64 {
    let t = s.trim_start();
    let mut end = t.len();
    while end > 0 {
        if let Ok(v) = t[..end].parse::<f64>() {
            return v;
        }
        end -= 1;
    }
    0.0
}

impl DataProvider for DbProviderBackend {
    fn base(&self) -> &ProviderBase {
        &self.base
    }
    fn base_mut(&mut self) -> &mut ProviderBase {
        &mut self.base
    }

    fn get_row_count(&self) -> i32 {
        if !self.db.is_open() || self.visible_fields.is_empty() {
            return 0;
        }
        1 + (self.active_records.len() as i32)
    }

    fn get_col_count(&self) -> i32 {
        self.visible_fields.len() as i32
    }

    fn get_type(&self, row: i32, col: i32) -> i32 {
        if row <= 0 || !self.db.is_open() {
            return CELL_TEXT;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return CELL_TEXT;
        };
        let Some(fi) = self.db.get_field(fidx) else {
            return CELL_TEXT;
        };
        if fi.field_type == 11 {
            if self.bin_mode == 1 {
                CELL_PIC_DATA
            } else {
                CELL_BIN_DATA
            }
        } else {
            CELL_TEXT
        }
    }

    fn get_input_type(&self, row: i32, col: i32) -> i32 {
        if row <= 0 || !self.db.is_open() {
            return 0;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return 0;
        };
        let Some(fi) = self.db.get_field(fidx) else {
            return 0;
        };
        if (1..=8).contains(&fi.field_type) {
            fi.field_type
        } else {
            0
        }
    }

    fn get_text(&mut self, row: i32, col: i32) -> String {
        if !self.db.is_open() {
            return String::new();
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return String::new();
        };
        let (ftype, fname) = {
            let Some(fi) = self.db.get_field(fidx) else {
                return String::new();
            };
            (fi.field_type, fi.name_str().to_owned())
        };
        if row == 0 {
            return fname;
        }
        let Some(phys) = self.physical_rec_for_row(row) else {
            return String::new();
        };
        let Ok(raw) = self.db.read_field_raw(fidx, Some(phys)) else {
            return String::new();
        };
        match ftype {
            1 => raw.first().map_or_else(|| "0".to_owned(), |&b| b.to_string()),
            2 => {
                if raw.len() >= 2 {
                    i16::from_le_bytes([raw[0], raw[1]]).to_string()
                } else {
                    "0".to_owned()
                }
            }
            3 => {
                if raw.len() >= 4 {
                    i32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]).to_string()
                } else {
                    "0".to_owned()
                }
            }
            4 => {
                if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    i64::from_le_bytes(b).to_string()
                } else {
                    "0".to_owned()
                }
            }
            5 => {
                if raw.len() >= 4 {
                    let v = f32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]);
                    data_src::format_f64_compact(v as f64)
                } else {
                    "0".to_owned()
                }
            }
            6 => {
                if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    data_src::format_f64_compact(f64::from_le_bytes(b))
                } else {
                    "0".to_owned()
                }
            }
            7 => {
                if raw.first().is_some_and(|&b| b != 0) {
                    "真".to_owned()
                } else {
                    "假".to_owned()
                }
            }
            8 => {
                let d = if raw.len() >= 8 {
                    let mut b = [0u8; 8];
                    b.copy_from_slice(&raw[..8]);
                    f64::from_le_bytes(b)
                } else {
                    datetime::MIN_OLE_DATE
                };
                datetime::format_datetime_utf8(d, 1)
            }
            10 | 12 => String::from_utf8_lossy(&raw).into_owned(),
            _ => String::new(),
        }
    }

    fn set_text(&mut self, row: i32, col: i32, text: &str) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 {
            return false;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return false;
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return false;
        };
        let Some(ftype) = self.db.get_field(fidx).map(|f| f.field_type) else {
            return false;
        };
        match ftype {
            1 => {
                let v = parse_i64_loose(text).clamp(0, 255) as u8;
                self.db.write_field_raw(fidx, &[v], Some(phys)) == 0
            }
            2 => {
                let v = parse_i64_loose(text).clamp(-32768, 32767) as i16;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            3 => {
                let v = parse_i64_loose(text) as i32;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            4 => {
                let v = parse_i64_loose(text);
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            5 => {
                let v = parse_f64_loose(text) as f32;
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            6 => {
                let v = parse_f64_loose(text);
                self.db.write_field_raw(fidx, &v.to_le_bytes(), Some(phys)) == 0
            }
            7 => {
                let v = if data_src::str_to_bool(text) { 1u8 } else { 0u8 };
                self.db.write_field_raw(fidx, &[v], Some(phys)) == 0
            }
            8 => {
                let d = datetime::parse_datetime_utf8(text).unwrap_or(datetime::MIN_OLE_DATE);
                self.db.write_field_raw(fidx, &d.to_le_bytes(), Some(phys)) == 0
            }
            10 | 12 => self.db.write_field_raw(fidx, text.as_bytes(), Some(phys)) == 0,
            _ => false,
        }
    }

    fn get_data(&mut self, row: i32, col: i32) -> Vec<u8> {
        if !self.db.is_open() || row <= 0 {
            return Vec::new();
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return Vec::new();
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return Vec::new();
        };
        if self.db.get_field(fidx).map(|f| f.field_type) != Some(11) {
            return Vec::new();
        }
        self.db.read_field_raw(fidx, Some(phys)).unwrap_or_default()
    }

    fn set_data(&mut self, row: i32, col: i32, data: &[u8]) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 {
            return false;
        }
        let Some(fidx) = self.field_idx_for_col(col) else {
            return false;
        };
        let Some(phys) = self.physical_rec_for_row(row) else {
            return false;
        };
        if self.db.get_field(fidx).map(|f| f.field_type) != Some(11) {
            return false;
        }
        self.db.write_field_raw(fidx, data, Some(phys)) == 0
    }

    fn init_size(&mut self, rows: i32, cols: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || cols != self.get_col_count() {
            return false;
        }
        let r = rows.max(1);
        if self.db.zap() != 0 {
            return false;
        }
        for _ in 0..(r - 1) {
            if self.db.append_blank() != 0 {
                break;
            }
        }
        self.rebuild_maps();
        true
    }

    fn insert_row(&mut self, row: i32, count: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || count <= 0 {
            return false;
        }
        if row < self.get_row_count() {
            return false;
        }
        for _ in 0..count {
            if self.db.append_blank() != 0 {
                return false;
            }
        }
        self.rebuild_maps();
        true
    }

    fn remove_row(&mut self, row: i32, count: i32) -> bool {
        if !self.db.is_open() || self.db.is_read_only() || row <= 0 || count <= 0 {
            return false;
        }
        let start = (row - 1) as usize;
        if start >= self.active_records.len() {
            return false;
        }
        let del = (count as usize).min(self.active_records.len() - start);
        let to_del: Vec<i32> = self.active_records[start..(start + del)].to_vec();
        for phys in to_del {
            let _ = self.db.set_record_deleted(phys, true);
        }
        self.rebuild_maps();
        true
    }
}
