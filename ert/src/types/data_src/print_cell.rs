use super::*;

// 3. PrintInfAbi & PrintInfo (Exact 19-field type 39 layout)

#[repr(C)]
#[derive(Copy, Clone)]
pub(crate) struct PrintInfAbi {
    pub paper: i32,
    pub orient: i32,
    pub left_margin: i32,
    pub top_margin: i32,
    pub right_margin: i32,
    pub bottom_margin: i32,
    pub page_num: i32,
    pub print_copies: i32,
    pub first_page_num: i32,
    pub is_print_file: i32,
    pub file_name: *mut c_char,
    pub auto_fill: i32,
    pub auto_add_line: i32,
    pub page_mode: i32,
    pub range_mode: i32,
    pub begin: i32,
    pub end: i32,
    pub lines_per_page: i32,
    pub scale: i32,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct PrintInfo {
    pub paper: i32,
    pub orient: i32,
    pub left_margin: i32,
    pub top_margin: i32,
    pub right_margin: i32,
    pub bottom_margin: i32,
    pub page_num: i32,
    pub print_copies: i32,
    pub first_page_num: i32,
    pub is_print_file: bool,
    pub file_name: String,
    pub auto_fill: bool,
    pub auto_add_line: bool,
    pub page_mode: i32,
    pub range_mode: i32,
    pub begin: i32,
    pub end: i32,
    pub lines_per_page: i32,
    pub scale: i32,
}

impl Default for PrintInfo {
    fn default() -> Self {
        Self {
            paper: 0,
            orient: 0,
            left_margin: 230,
            top_margin: 230,
            right_margin: 230,
            bottom_margin: 230,
            page_num: 0,
            print_copies: 1,
            first_page_num: 1,
            is_print_file: false,
            file_name: String::new(),
            auto_fill: false,
            auto_add_line: false,
            page_mode: 0,
            range_mode: 0,
            begin: 1,
            end: 0,
            lines_per_page: 0,
            scale: 0,
        }
    }
}

impl PrintInfo {
    pub fn paper_dimensions_01mm(&self) -> (i32, i32) {
        const PAPERS: [(i32, i32); 17] = [
            (2100, 2970), // 0: 默认纸 (A4)
            (2970, 4200), // 1: A3
            (2100, 2970), // 2: A4
            (1480, 2100), // 3: A5
            (2500, 3540), // 4: B4
            (1820, 2570), // 5: B5
            (2150, 2750), // 6: 四开
            (1460, 2150), // 7: 十六开
            (970, 1510),  // 8: 三十二开
            (2160, 2790), // 9: 信纸
            (2160, 3550), // 10: 法律用纸
            (1840, 2660), // 11: 行政用纸
            (1400, 2160), // 12: 声明
            (2790, 4320), // 13: 小报
            (2160, 2790), // 14: 笔记
            (4320, 2790), // 15: 帐本
            (2160, 3300), // 16: 对开纸
        ];
        let idx = if self.paper >= 0 && (self.paper as usize) < PAPERS.len() {
            self.paper as usize
        } else {
            0
        };
        let (mut w, mut h) = PAPERS[idx];
        if self.orient == 1 {
            core::mem::swap(&mut w, &mut h);
        }
        (w, h)
    }

    pub fn page_width(&self) -> i32 {
        let (w, _) = self.paper_dimensions_01mm();
        (w - self.left_margin - self.right_margin).max(1)
    }

    pub fn page_height(&self) -> i32 {
        let (_, h) = self.paper_dimensions_01mm();
        (h - self.top_margin - self.bottom_margin).max(1)
    }

    pub unsafe fn validate_and_apply(&mut self, abi: &PrintInfAbi) -> bool {
        if abi.paper < 0 || abi.paper > 16 {
            return false;
        }
        if abi.orient < 0 || abi.orient > 1 {
            return false;
        }
        if abi.left_margin < 0
            || abi.top_margin < 0
            || abi.right_margin < 0
            || abi.bottom_margin < 0
        {
            return false;
        }
        if abi.page_num < 0 || abi.page_num > 6 {
            return false;
        }
        if abi.print_copies < 1 {
            return false;
        }
        if abi.page_mode < 0 || abi.page_mode > 2 {
            return false;
        }
        if abi.range_mode < 0 || abi.range_mode > 2 {
            return false;
        }
        if abi.lines_per_page < 0 {
            return false;
        }
        if abi.scale != 0 && abi.scale != -1 && abi.scale != -2 && (abi.scale < 20 || abi.scale > 1000)
        {
            return false;
        }

        self.paper = abi.paper;
        self.orient = abi.orient;
        self.left_margin = abi.left_margin;
        self.top_margin = abi.top_margin;
        self.right_margin = abi.right_margin;
        self.bottom_margin = abi.bottom_margin;
        self.page_num = abi.page_num;
        self.print_copies = abi.print_copies;
        self.first_page_num = abi.first_page_num;
        self.is_print_file = abi.is_print_file != 0;
        self.file_name = if abi.file_name.is_null() {
            String::new()
        } else {
            core::ffi::CStr::from_ptr(abi.file_name)
                .to_string_lossy()
                .into_owned()
        };
        self.auto_fill = abi.auto_fill != 0;
        self.auto_add_line = abi.auto_add_line != 0;
        self.page_mode = abi.page_mode;
        self.range_mode = abi.range_mode;
        self.begin = abi.begin;
        self.end = abi.end;
        self.lines_per_page = abi.lines_per_page;
        self.scale = abi.scale;
        true
    }

    pub fn to_abi_alloc(&self) -> PrintInfAbi {
        PrintInfAbi {
            paper: self.paper,
            orient: self.orient,
            left_margin: self.left_margin,
            top_margin: self.top_margin,
            right_margin: self.right_margin,
            bottom_margin: self.bottom_margin,
            page_num: self.page_num,
            print_copies: self.print_copies,
            first_page_num: self.first_page_num,
            is_print_file: if self.is_print_file { 1 } else { 0 },
            file_name: edk::host::clone_text(&self.file_name),
            auto_fill: if self.auto_fill { 1 } else { 0 },
            auto_add_line: if self.auto_add_line { 1 } else { 0 },
            page_mode: self.page_mode,
            range_mode: self.range_mode,
            begin: self.begin,
            end: self.end,
            lines_per_page: self.lines_per_page,
            scale: self.scale,
        }
    }

    pub fn write(&self, wr: &mut PropWriter) {
        wr.write_u32(1);
        wr.write_i32(self.paper);
        wr.write_i32(self.orient);
        wr.write_i32(self.left_margin);
        wr.write_i32(self.top_margin);
        wr.write_i32(self.right_margin);
        wr.write_i32(self.bottom_margin);
        wr.write_i32(self.page_num);
        wr.write_i32(self.print_copies);
        wr.write_i32(self.first_page_num);
        wr.write_i32(if self.is_print_file { 1 } else { 0 });
        wr.write_string(&self.file_name);
        wr.write_i32(if self.auto_fill { 1 } else { 0 });
        wr.write_i32(if self.auto_add_line { 1 } else { 0 });
        wr.write_i32(self.page_mode);
        wr.write_i32(self.range_mode);
        wr.write_i32(self.begin);
        wr.write_i32(self.end);
        wr.write_i32(self.lines_per_page);
        wr.write_i32(self.scale);
    }

    pub fn read(&mut self, rd: &mut PropReader<'_>) -> bool {
        let Some(ver) = rd.read_u32() else {
            return false;
        };
        if ver > 1 {
            return false;
        }
        let Some(paper) = rd.read_i32() else { return false };
        let Some(orient) = rd.read_i32() else { return false };
        let Some(lm) = rd.read_i32() else { return false };
        let Some(tm) = rd.read_i32() else { return false };
        let Some(rm) = rd.read_i32() else { return false };
        let Some(bm) = rd.read_i32() else { return false };
        let Some(pn) = rd.read_i32() else { return false };
        let Some(pc) = rd.read_i32() else { return false };
        let Some(fpn) = rd.read_i32() else { return false };
        let Some(pf) = rd.read_i32() else { return false };
        let Some(fnm) = rd.read_string(false) else { return false };
        let Some(af) = rd.read_i32() else { return false };
        let Some(al) = rd.read_i32() else { return false };
        let Some(pm) = rd.read_i32() else { return false };
        let Some(rgm) = rd.read_i32() else { return false };
        let Some(beg) = rd.read_i32() else { return false };
        let Some(end) = rd.read_i32() else { return false };
        let Some(lpp) = rd.read_i32() else { return false };
        let Some(sc) = rd.read_i32() else { return false };
        if !rd.is_ok() {
            return false;
        }
        self.paper = paper;
        self.orient = orient;
        self.left_margin = lm;
        self.top_margin = tm;
        self.right_margin = rm;
        self.bottom_margin = bm;
        self.page_num = pn;
        self.print_copies = pc;
        self.first_page_num = fpn;
        self.is_print_file = pf != 0;
        self.file_name = fnm;
        self.auto_fill = af != 0;
        self.auto_add_line = al != 0;
        self.page_mode = pm;
        self.range_mode = rgm;
        self.begin = beg;
        self.end = end;
        self.lines_per_page = lpp;
        self.scale = sc;
        true
    }
}

// 4. Cell Model & Formatting / File Helpers

pub(crate) fn str_to_bool(s: &str) -> bool {
    let t = s.trim_matches(|c| c == ' ' || c == '\t');
    if t.is_empty() {
        return false;
    }
    t == "真" || t == "1" || t == "是" || t.eq_ignore_ascii_case("true")
}

pub(crate) fn bool_to_str(v: bool) -> &'static str {
    if v {
        "真"
    } else {
        "假"
    }
}

pub(super) fn parse_i64_prefix(s: &str) -> i64 {
    let t = s.trim_start();
    let bytes = t.as_bytes();
    let mut i = 0usize;
    if i < bytes.len() && (bytes[i] == b'+' || bytes[i] == b'-') {
        i += 1;
    }
    let start_digits = i;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        i += 1;
    }
    if i == start_digits {
        return 0;
    }
    t[..i].parse::<i64>().unwrap_or(0)
}

pub(super) fn parse_f64_prefix(s: &str) -> f64 {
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

pub(crate) fn format_f64_compact(v: f64) -> String {
    if !v.is_finite() {
        return "0".to_owned();
    }
    if v == 0.0 {
        return "0".to_owned();
    }
    if v.fract() == 0.0 && v.abs() < 1e15 {
        return format!("{}", v as i64);
    }
    let s = format!("{:.15}", v);
    if s.contains('.') {
        s.trim_end_matches('0').trim_end_matches('.').to_owned()
    } else {
        s
    }
}

pub(crate) fn format_input_text(raw: &str, input_type: i32) -> String {
    if input_type <= 0 || raw.is_empty() {
        return raw.to_owned();
    }
    match input_type {
        1 => parse_i64_prefix(raw).clamp(0, 255).to_string(),
        2 => parse_i64_prefix(raw).clamp(-32768, 32767).to_string(),
        3 => parse_i64_prefix(raw).clamp(i32::MIN as i64, i32::MAX as i64).to_string(),
        4 => parse_i64_prefix(raw).to_string(),
        5 => {
            let v = parse_f64_prefix(raw) as f32;
            format_f64_compact(v as f64)
        }
        6 => format_f64_compact(parse_f64_prefix(raw)),
        7 => bool_to_str(str_to_bool(raw)).to_owned(),
        8 => raw.to_owned(),
        _ => raw.to_owned(),
    }
}

pub(crate) fn write_bytes_to_file(path_utf8: &str, data: &[u8]) -> bool {
    if path_utf8.is_empty() {
        return false;
    }
    std::fs::write(path_utf8, data).is_ok()
}

pub(crate) fn read_bytes_from_file(path_utf8: &str) -> Option<Vec<u8>> {
    if path_utf8.is_empty() {
        return None;
    }
    std::fs::read(path_utf8).ok()
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Cell {
    pub cell_type: i32,
    pub text_color: u32,
    pub back_color: u32,
    pub font_name: String,
    pub font_size: i32,
    pub font_attr: i32,
    pub extra: i32,
    pub align_mode: i32,
    pub input_type: i32,
    pub pwd_mode: bool,
    pub read_only: bool,
    pub line_flags: i32,
    pub cmb_flags: u8,
    pub text: String,
    pub data: Vec<u8>,
}

impl Default for Cell {
    fn default() -> Self {
        Self {
            cell_type: CELL_TEXT,
            text_color: 0,
            back_color: CLR_DEFAULT,
            font_name: "宋体".to_owned(),
            font_size: DEFAULT_FONT_SIZE,
            font_attr: 0,
            extra: DEFAULT_EXTRA,
            align_mode: 1,
            input_type: 0,
            pwd_mode: false,
            read_only: false,
            line_flags: 0,
            cmb_flags: 0,
            text: String::new(),
            data: Vec::new(),
        }
    }
}

impl Cell {
    pub fn write(&self, wr: &mut PropWriter) {
        wr.write_u8(self.cell_type as u8);
        wr.write_u32(self.text_color);
        wr.write_u32(self.back_color);
        wr.write_string(&self.font_name);
        wr.write_i32(self.font_size);
        wr.write_i32(self.font_attr);
        wr.write_i32(self.extra);
        wr.write_i32(self.align_mode);
        wr.write_i32(self.input_type);
        let flg = (if self.pwd_mode { 1u8 } else { 0u8 }) | (if self.read_only { 2u8 } else { 0u8 });
        wr.write_u8(flg);
        wr.write_i32(self.line_flags);
        wr.write_u8(self.cmb_flags);
        if self.cell_type == CELL_TEXT || self.cell_type == CELL_PIC_FILE {
            wr.write_string(&self.text);
        } else {
            wr.write_blob(&self.data);
        }
    }

    pub fn read(&mut self, rd: &mut PropReader<'_>) -> bool {
        let Some(t) = rd.read_u8() else { return false };
        let Some(tc) = rd.read_u32() else { return false };
        let Some(bc) = rd.read_u32() else { return false };
        let Some(fnm) = rd.read_string(false) else { return false };
        let Some(fsz) = rd.read_i32() else { return false };
        let Some(fat) = rd.read_i32() else { return false };
        let Some(ex) = rd.read_i32() else { return false };
        let Some(am) = rd.read_i32() else { return false };
        let Some(it) = rd.read_i32() else { return false };
        let Some(flg) = rd.read_u8() else { return false };
        let Some(lf) = rd.read_i32() else { return false };
        let Some(cf) = rd.read_u8() else { return false };
        if !rd.is_ok() {
            return false;
        }
        let ct = t as i32;
        self.cell_type = if (CELL_TEXT..=CELL_BIN_DATA).contains(&ct) {
            ct
        } else {
            CELL_TEXT
        };
        self.text_color = tc;
        self.back_color = bc;
        self.font_name = fnm;
        self.font_size = fsz;
        self.font_attr = fat;
        self.extra = ex;
        self.align_mode = am;
        self.input_type = it;
        self.pwd_mode = (flg & 1) != 0;
        self.read_only = (flg & 2) != 0;
        self.line_flags = lf;
        self.cmb_flags = cf;
        self.text.clear();
        self.data.clear();
        if self.cell_type == CELL_TEXT || self.cell_type == CELL_PIC_FILE {
            let Some(s) = rd.read_string(false) else {
                return false;
            };
            self.text = s;
        } else {
            let Some(b) = rd.read_blob() else {
                return false;
            };
            self.data = b;
        }
        rd.is_ok()
    }
}
