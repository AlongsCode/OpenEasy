//! Full-table GRD archives. Original SDTW stores dimensions directly after
//! the header. SDLA has a distinct header and stores UTF-8 only.

use super::{
    Cell, DataProvider, PrintInfo, PropReader, PropWriter, CELL_BIN_DATA, CELL_PIC_DATA, CELL_PIC_FILE, CELL_TEXT,
};
use crate::runtime::ui_common::decode_legacy_gbk;

pub(super) const MAGIC_UTF8: u32 = u32::from_le_bytes(*b"SDLA");
const MAGIC_LEGACY: u32 = u32::from_le_bytes(*b"SDTW");
pub(super) const VERSION_UTF8: u32 = 1;

pub(super) struct Table {
    pub print: PrintInfo,
    pub fixed_rows: i32,
    pub fixed_cols: i32,
    pub row_heights: Vec<i32>,
    pub col_widths: Vec<i32>,
    pub cells: Vec<Cell>,
}

impl Table {
    pub(super) fn read(bytes: &[u8]) -> Option<Self> {
        let mut rd = PropReader::new(bytes);
        match rd.read_u32()? {
            MAGIC_UTF8 => Self::read_utf8(rd),
            // Earlier Rust releases used SDTW for the versioned layout too.
            MAGIC_LEGACY => Self::read_legacy(rd).or_else(|| Self::read_utf8(PropReader::new(&bytes[4..]))),
            _ => None,
        }
    }

    fn read_utf8(mut rd: PropReader<'_>) -> Option<Self> {
        if rd.read_u32()? != VERSION_UTF8 {
            return None;
        }
        let mut print = PrintInfo::default();
        if !print.read(&mut rd) {
            return None;
        }
        let fixed_rows = rd.read_i32()?;
        let fixed_cols = rd.read_i32()?;
        let rows = rd.read_i32()?;
        let cols = rd.read_i32()?;
        let mut table = Self::read_cells(rd, rows, cols, fixed_rows, fixed_cols, false)?;
        table.print = print;
        Some(table)
    }

    fn read_legacy(mut rd: PropReader<'_>) -> Option<Self> {
        let rows = rd.read_i32()?;
        let cols = rd.read_i32()?;
        let fixed_rows = rd.read_i32()?;
        let fixed_cols = rd.read_i32()?;
        Self::read_cells(rd, rows, cols, fixed_rows, fixed_cols, true)
    }

    fn read_cells(
        mut rd: PropReader<'_>, rows: i32, cols: i32, fixed_rows: i32, fixed_cols: i32,
        legacy: bool,
    ) -> Option<Self> {
        if !(0..=1_000_000).contains(&rows) || !(0..=10_000).contains(&cols)
            || !(0..=rows).contains(&fixed_rows) || !(0..=cols).contains(&fixed_cols)
        {
            return None;
        }
        let row_heights = (0..rows).map(|_| rd.read_i32()).collect::<Option<Vec<_>>>()?;
        let col_widths = (0..cols).map(|_| rd.read_i32()).collect::<Option<Vec<_>>>()?;
        let count = (rows as usize).checked_mul(cols as usize)?;
        let min_cell_bytes = if legacy { 24 } else { 43 };
        if count > rd.remaining() / min_cell_bytes {
            return None;
        }
        let cells = if legacy {
            (0..count).map(|_| read_legacy_cell(&mut rd)).collect::<Option<Vec<_>>>()?
        } else {
            (0..count).map(|_| {
                let mut cell = Cell::default();
                cell.read(&mut rd).then_some(cell)
            }).collect::<Option<Vec<_>>>()?
        };
        let print = if legacy { read_legacy_print(&mut rd)? } else { PrintInfo::default() };
        if rd.remaining() != 0 {
            return None;
        }
        Some(Self { print, fixed_rows, fixed_cols, row_heights, col_widths, cells })
    }

    pub(super) fn apply(self, provider: &mut (impl DataProvider + ?Sized)) -> bool {
        let cols = self.col_widths.len() as i32;
        if !provider.init_size(self.row_heights.len() as i32, cols) {
            return false;
        }
        provider.base_mut().print_info = self.print;
        provider.set_fixed_row_count(self.fixed_rows);
        provider.set_fixed_col_count(self.fixed_cols);
        for (row, height) in self.row_heights.into_iter().enumerate() {
            provider.set_row_height(row as i32, 1, height);
        }
        for (col, width) in self.col_widths.into_iter().enumerate() {
            provider.set_col_width(col as i32, 1, width);
        }
        for (index, cell) in self.cells.iter().enumerate() {
            let row = (index / cols as usize) as i32;
            let col = (index % cols as usize) as i32;
            provider.apply_cell_snapshot(row, col, cell);
        }
        true
    }

    #[cfg(any(windows, test))]
    pub(super) fn to_utf8(&self) -> Vec<u8> {
        let heights = &self.row_heights;
        let widths = &self.col_widths;
        let mut wr = PropWriter::new();
        write_header(&mut wr, &self.print, self.fixed_rows, self.fixed_cols, heights.len(), widths.len());
        for &size in heights.iter().chain(widths) {
            wr.write_i32(size);
        }
        for cell in &self.cells {
            cell.write(&mut wr);
        }
        wr.into_bytes()
    }
}

pub(super) fn write_header(
    wr: &mut PropWriter, print: &PrintInfo, fixed_rows: i32, fixed_cols: i32,
    rows: usize, cols: usize,
) {
    wr.write_u32(MAGIC_UTF8);
    wr.write_u32(VERSION_UTF8);
    print.write(wr);
    wr.write_i32(fixed_rows);
    wr.write_i32(fixed_cols);
    wr.write_i32(rows as i32);
    wr.write_i32(cols as i32);
}

// Bit positions verified against the original CELL accessors and data-source commands.
const PIC_FILE: u32 = 1 << 17;
const PIC_DATA: u32 = 1 << 15;
const BIN_DATA: u32 = 1 << 16;
const PASSWORD: u32 = 1 << 26;
const READ_ONLY: u32 = 1 << 27;

fn read_legacy_cell(rd: &mut PropReader<'_>) -> Option<Cell> {
    let flags = rd.read_u32()?;
    let text_color = rd.read_u32()?;
    let back_color = rd.read_u32()?;
    let font_size = i32::from(rd.read_i16()?);
    let extra = i32::from(rd.read_i16()?);
    let font_name = read_legacy_text(&rd.read_blob()?)?;
    let payload = rd.read_blob()?;
    let (cell_type, text, data) = if flags & BIN_DATA != 0 {
        (CELL_BIN_DATA, String::new(), payload)
    } else if flags & PIC_DATA != 0 {
        (CELL_PIC_DATA, String::new(), payload)
    } else {
        let kind = if flags & PIC_FILE != 0 { CELL_PIC_FILE } else { CELL_TEXT };
        (kind, read_legacy_text(&payload)?, Vec::new())
    };
    let align = (flags & 0xf) as i32;
    Some(Cell {
        cell_type, text_color, back_color, font_name, font_size, extra,
        font_attr: ((flags >> 11) & 0xf) as i32,
        align_mode: if (1..=14).contains(&align) { align } else { 1 },
        input_type: ((flags >> 22) & 0xf) as i32,
        pwd_mode: flags & PASSWORD != 0,
        read_only: flags & READ_ONLY != 0,
        line_flags: (((flags >> 4) & 0xf) | ((flags >> 2) & 0x01c0)) as i32,
        cmb_flags: ((flags >> 18) & 0xf) as u8,
        text,
        data,
    })
}

fn read_legacy_text(bytes: &[u8]) -> Option<String> {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    decode_legacy_gbk(&bytes[..end])
}

fn read_legacy_print(rd: &mut PropReader<'_>) -> Option<PrintInfo> {
    let mut print = PrintInfo::default();
    // Older producers can omit the print trailer.
    if rd.remaining() == 0 {
        return Some(print);
    }
    print.left_margin = rd.read_i32()?;
    print.top_margin = rd.read_i32()?;
    print.right_margin = rd.read_i32()?;
    print.bottom_margin = rd.read_i32()?;
    print.page_num = i32::from(rd.read_i16()?);
    print.scale = i32::from(rd.read_i16()?);
    // The original archive stores Win32 paper IDs, while PrintInfo uses Easy Language IDs.
    const PAPER_IDS: [i16; 17] = [0, 8, 9, 11, 12, 13, 15, 93, 94, 1, 5, 7, 6, 3, 18, 4, 14];
    let paper = rd.read_i16()?;
    print.paper = PAPER_IDS.iter().position(|&id| id == paper)
        .map_or_else(|| i32::from(paper) + 999, |index| index as i32);
    print.orient = i32::from(rd.read_i16()? == 2);
    print.auto_fill = rd.read_i32()? != 0;
    print.auto_add_line = rd.read_i32()? != 0;
    print.lines_per_page = rd.read_i32()?;
    // The embedded 5.9 sample includes one additional zero DWORD.
    if rd.remaining() == 4 && rd.read_u32()? != 0 {
        return None;
    }
    Some(print)
}

#[cfg(windows)]
pub(super) fn is_legacy_header(bytes: &[u8]) -> bool {
    bytes.starts_with(&MAGIC_LEGACY.to_le_bytes())
}

#[cfg(windows)]
pub(super) fn save_upgrade(path: &std::path::Path, original: &[u8], converted: &[u8]) -> std::io::Result<()> {
    use std::fs;
    use std::io::{Error, ErrorKind, Write};
    use std::sync::atomic::{AtomicUsize, Ordering};

    static NEXT_TEMP: AtomicUsize = AtomicUsize::new(0);
    let mut backup = path.as_os_str().to_os_string();
    backup.push(".before-utf8.bak");
    let mut temporary = path.as_os_str().to_os_string();
    temporary.push(format!(".utf8-{}-{}.tmp", std::process::id(), NEXT_TEMP.fetch_add(1, Ordering::Relaxed)));
    let mut output = fs::OpenOptions::new().write(true).create_new(true).open(&temporary)?;
    let result = (|| {
        output.write_all(converted)?;
        output.sync_all()?;
        drop(output);
        if fs::read(path)? != original {
            return Err(Error::new(ErrorKind::InvalidData, "GRD changed during upgrade"));
        }
        match fs::hard_link(path, &backup) {
            Ok(()) => {}
            Err(err) if err.kind() == ErrorKind::AlreadyExists && fs::read(&backup)? == original => {}
            Err(err) => return Err(err),
        }
        fs::rename(&temporary, path)
    })();
    if result.is_err() {
        let _ = fs::remove_file(&temporary);
    }
    result
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::types::data_src::{NormalProvider, CMB_LEFT, CMB_RIGHT, FONT_BOLD, LINE_TOP};

    #[test]
    fn legacy_grd_upgrades_without_losing_cells_and_merged_layout() {
        let mut legacy = PropWriter::new();
        legacy.write_u32(MAGIC_LEGACY);
        for n in [1, 2, 0, 0, 68, 230, 190] {
            legacy.write_i32(n);
        }
        // One row is intentional: its row count is also the old Rust format's version.
        legacy.write_u32((1 << 20) | (1 << 11) | (1 << 5) | 5);
        legacy.write_u32(0);
        legacy.write_u32(0xff00_0000);
        legacy.write_i16(42);
        legacy.write_i16(9);
        legacy.write_blob(b"\xcb\xce\xcc\xe5");
        legacy.write_blob(b"\xd1\xa7\xc9\xfa\0");
        legacy.write_u32((1 << 18) | BIN_DATA | 1);
        legacy.write_u32(0);
        legacy.write_u32(0xff00_0000);
        legacy.write_i16(42);
        legacy.write_i16(9);
        legacy.write_blob(&[]);
        legacy.write_blob(&[0xff, 0x80, 0x00]);
        for n in [250, 260, 270, 280] {
            legacy.write_i32(n);
        }
        for n in [3, 120, 9, 2] {
            legacy.write_i16(n);
        }
        for n in [1, 1, 12] {
            legacy.write_i32(n);
        }

        let bytes = legacy.into_bytes();
        assert!(Table::read(&bytes[..bytes.len() - 1]).is_none());
        let table = Table::read(&bytes).unwrap();
        assert_eq!(table.row_heights, [68]);
        assert_eq!(table.col_widths, [230, 190]);
        assert_eq!(table.cells[0].text, "学生");
        assert_eq!(table.cells[0].font_name, "宋体");
        assert_eq!(table.cells[0].font_attr, FONT_BOLD);
        assert_eq!(table.cells[0].line_flags, LINE_TOP);
        assert_eq!(table.cells[0].cmb_flags, CMB_RIGHT);
        assert_eq!(table.cells[1].cmb_flags, CMB_LEFT);
        assert_eq!(table.cells[1].data, [0xff, 0x80, 0x00]);
        assert_eq!(table.print.page_num, 3);
        assert_eq!(table.print.paper, 2);
        assert_eq!(table.print.orient, 1);
        assert_eq!(table.print.scale, 120);
        assert_eq!(table.print.lines_per_page, 12);

        let current = table.to_utf8();
        assert!(current.starts_with(b"SDLA"));
        let mut saved_before_magic_change = current.clone();
        saved_before_magic_change[..4].copy_from_slice(b"SDTW");
        let mut provider = NormalProvider::new(0, 0);
        for bytes in [&current, &saved_before_magic_change] {
            assert!(provider.load_ds(bytes));
            assert_eq!(provider.save_ds(), current);
        }
    }
}
