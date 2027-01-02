//! Reads legacy Easy Language `.EDB` (`WEDB` / `WCDB`) and saves UTF-8 version 1.1,
//! `.EDT` (`WEDT`, 512B doubly-linked memo/blob pages), `.ENX` (`WENX`, 224B
//! header B+ tree index with 18-page write-back cache), 4096-byte random-access
//! Block-RC4 + MD5 encryption (`CCryptFile`), multi-user OS byte-range locking
//! (Win32 or Unix OFD locks), C ABI `SDT_STATEMENT` callbacks, and Win32 UTF-16
//! (`*W`) record/password dialogs.

use core::cmp::Ordering;
use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::collections::{BTreeMap, BTreeSet};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::{atomic::{AtomicUsize, Ordering as AtomicOrdering}, Mutex, OnceLock};

use edk::abi::{
    DataType, MDataInf, DT_IS_ARY, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME,
    SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT,
    SDT_STATEMENT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::runtime::file_io::crypt::{self, BlockRc4Codec, Rc4Key};
use crate::runtime::file_io::locking::{retry_lock, DiskFile, SHARE_EXCLUSIVE_REPLACE};
use std::io::ErrorKind;
use crate::runtime::{datetime, legacy_text::decode_legacy_gbk, value};

mod io;
mod memo;
mod index;
mod database;
mod workspace;
mod commands;
#[cfg(all(windows, not(feature = "ert")))]
mod ui_dialogs;
#[cfg(test)]
mod tests;

pub use io::*;
use memo::*;
pub use index::*;
pub use database::*;
pub use workspace::*;
pub use commands::*;

// 1. Exact Easy Language EDB Error Table (0..-80, UTF-8)

pub fn get_error_message(code: i32) -> &'static str {
    match code {
        0 => "",
        -1 => "未知错误",
        -2 => "创建数据库失败",
        -3 => "指定文件未找到",
        -4 => "无效的路径",
        -5 => "打开文件过多",
        -6 => "指定文件不能被访问",
        -7 => "无效的文件号",
        -8 => "不能删除现行工作目录",
        -9 => "创建目录过多",
        -10 => "文件指针定位失败",
        -11 => "访问文件时硬件产生故障",
        -12 => "访问文件时产生共享冲突",
        -13 => "加锁文件失败",
        -14 => "磁盘空间不够",
        -15 => "已经到达文件尾",
        -16 => "字段数目必须大于 0 ",
        -17 => "无效的字段类型",
        -18 => "无效的字段名称。名称首字符必须为全半角字母或汉字，其他字符必须为全半角字母、全半角数字或汉字。名称长度必须小于 16 字符",
        -19 => "无效的字段尺寸",
        -20 => "存在重复的字段名称",
        -21 => "打开指定数据库失败",
        -22 => "指定文件不是数据库文件",
        -23 => "指定数据库文件版本太高，无法读入，请升级系统软件",
        -24 => "无效的别名。别名首字符必须为全半角字母或汉字，其他字符必须为全半角字母、全半角数字或汉字",
        -25 => "已经越过数据库的首记录",
        -26 => "已经越过数据库的末记录",
        -27 => "当前未打开数据库",
        -28 => "加锁失败",
        -29 => "解锁失败",
        -30 => "打开指定索引文件失败",
        -31 => "指定文件不是数据库索引文件或已被损坏",
        -32 => "索引文件的版本与数据库本身不一致",
        -33 => "索引文件已经被打开",
        -34 => "为同一数据库打开索引文件过多",
        -35 => "读入数据库辅助文件失败",
        -36 => "数据库辅助文件的版本与数据库本身不一致",
        -37 => "指定文件不是数据库辅助文件或已被损坏",
        -38 => "指定数据库已经被打开",
        -39 => "索引所使用的字段太多",
        -40 => "未找到指定字段",
        -41 => "创建数据库索引文件失败",
        -42 => "索引所使用的字段不能为备注或者字节集类型",
        -43 => "不能找到索引所使用的字段",
        -44 => "指定记录不存在",
        -45 => "分配内存空间失败",
        -46 => "读指定字段失败",
        -47 => "写指定字段失败",
        -48 => "数据库文件尺寸错误",
        -49 => "数据库索引文件尺寸错误",
        -50 => "创建数据库辅助文件失败",
        -51 => "加入索引项目失败",
        -52 => "访问索引项目失败",
        -53 => "索引所使用字段的尺寸与数据库内的字段不一致",
        -54 => "索引所使用字段的类型与数据库内的字段不一致",
        -55 => "内存不足",
        -56 => "索引字段的尺寸过大",
        -57 => "已到最后一个索引项",
        -58 => "找不到指定记录的索引项",
        -59 => "访问数据库的辅助文件失败",
        -60 => "现行记录不存在",
        -61 => "指定字段不存在",
        -62 => "读记录失败",
        -63 => "写记录失败",
        -64 => "更改索引失败",
        -65 => "取数据库记录数失败",
        -66 => "未打开指定数据库",
        -67 => "未设置当前数据库",
        -68 => "找不到指定的索引",
        -69 => "未设置当前索引",
        -70 => "字段类型错误",
        -71 => "未指定字段或者字段类型错误",
        -72 => "所提供数据的类型与字段类型不匹配",
        -73 => "所提供欲查找数据的数目与当前索引的索引字段数不相等",
        -74 => "数据库的共享打开方式不是“#禁止读写”",
        -75 => "计算表达式出错",
        -76 => "表达式类型错误",
        -77 => "非企业版所编译的程序不能打开超过10000条记录的数据库",
        -78 => "未提供数据库访问密码或提供了错误的密码",
        -79 => "修改访问密码时更新数据库数据失败",
        -80 => "无效的密码文本",
        _ => "未知错误",
    }
}

// 4. Little-Endian Helpers & EDB Field/Path Utilities

#[inline]
fn rd_u32(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}
#[inline]
fn rd_i32(b: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}
#[inline]
fn rd_i16(b: &[u8], off: usize) -> i16 {
    i16::from_le_bytes([b[off], b[off + 1]])
}
#[inline]
fn rd_i64(b: &[u8], off: usize) -> i64 {
    i64::from_le_bytes([
        b[off],
        b[off + 1],
        b[off + 2],
        b[off + 3],
        b[off + 4],
        b[off + 5],
        b[off + 6],
        b[off + 7],
    ])
}
#[inline]
fn rd_f32(b: &[u8], off: usize) -> f32 {
    f32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}
#[inline]
fn rd_f64(b: &[u8], off: usize) -> f64 {
    f64::from_le_bytes([
        b[off],
        b[off + 1],
        b[off + 2],
        b[off + 3],
        b[off + 4],
        b[off + 5],
        b[off + 6],
        b[off + 7],
    ])
}
#[inline]
fn wr_u32(b: &mut [u8], off: usize, v: u32) {
    b[off..off + 4].copy_from_slice(&v.to_le_bytes());
}
#[inline]
fn wr_i32(b: &mut [u8], off: usize, v: i32) {
    b[off..off + 4].copy_from_slice(&v.to_le_bytes());
}
#[inline]
fn wr_i16(b: &mut [u8], off: usize, v: i16) {
    b[off..off + 2].copy_from_slice(&v.to_le_bytes());
}

pub const EDB_MAGIC: u32 = 0x4244_4557; // "WEDB"
pub const EDB_CRYPT_MAGIC: u32 = 0x4244_4357; // "WCDB"
const LEGACY_EDB_VERSION: u32 = 0x0001_0000;
pub const EDB_VERSION: u32 = 0x0001_0001;
const LEGACY_FIELD_NAME_BYTES: usize = 20;
const UTF8_FIELD_NAME_BYTES: usize = 32;
const EDB_HEADER_SIZE: usize = 112;
const MAX_UTF8_TEXT_WIDTH: i32 = 3 * 1024;
pub const EDT_MAGIC: u32 = 0x5444_4557; // "WEDT"
pub const ENX_MAGIC: u32 = 0x584E_4557; // "WENX"

pub const MEMO_PAGE_SIZE: usize = 512;
const MEMO_PAGE_HEADER_SIZE: usize = 12;
const MEMO_PAYLOAD_CAP: usize = 500;

#[inline]
pub const fn edb_field_fixed_size(field_type: i32) -> i32 {
    match field_type {
        1 | 7 => 1,
        2 => 2,
        3 | 5 | 9 | 11 | 12 => 4,
        4 | 6 | 8 => 8,
        10 => 0,
        _ => -1,
    }
}

#[inline]
pub const fn edb_field_size(field_type: i32, width: i32) -> i32 {
    if field_type == 10 {
        width
    } else {
        edb_field_fixed_size(field_type)
    }
}

#[inline]
pub const fn field_type_to_sdt(ft: i32) -> DataType {
    match ft {
        1 => SDT_BYTE,
        2 => SDT_SHORT,
        3 => SDT_INT,
        4 => SDT_INT64,
        5 => SDT_FLOAT,
        6 => SDT_DOUBLE,
        7 => SDT_BOOL,
        8 => SDT_DATE_TIME,
        9 => SDT_SUB_PTR,
        10 | 12 => SDT_TEXT,
        11 => SDT_BIN,
        _ => SDT_NULL,
    }
}

pub fn ieq_name(a: &str, b: &str) -> bool {
    a.eq_ignore_ascii_case(b)
}

fn cstr_slice(buf: &[u8]) -> &str {
    let end = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
    core::str::from_utf8(&buf[..end]).unwrap_or("")
}

fn ensure_default_ext(path_u8: &str, ext_no_dot: &str) -> String {
    if path_u8.is_empty() {
        return String::new();
    }
    let p = Path::new(path_u8);
    if p.extension().is_none() {
        format!("{path_u8}.{ext_no_dot}")
    } else {
        path_u8.to_owned()
    }
}

fn replace_ext(path_u8: &str, ext_no_dot: &str) -> String {
    let mut p = PathBuf::from(path_u8);
    p.set_extension(ext_no_dot);
    p.to_string_lossy().into_owned()
}

fn memo_path(db_path: &str) -> PathBuf {
    let upper = PathBuf::from(replace_ext(db_path, "EDT"));
    let lower = PathBuf::from(replace_ext(db_path, "edt"));
    if !upper.exists() && lower.exists() { lower } else { upper }
}

fn legacy_backup(path: &Path) -> PathBuf {
    let mut name = path.as_os_str().to_os_string();
    name.push(".before-utf8.bak");
    PathBuf::from(name)
}

fn legacy_text(bytes: &[u8], known_gbk: bool) -> Option<String> {
    if !known_gbk {
        if let Ok(text) = core::str::from_utf8(bytes) {
            return Some(text.to_owned());
        }
    }
    decode_legacy_gbk(bytes)
}

fn normalize_lexical(path: &Path) -> PathBuf {
    use std::path::Component;
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                let _ = out.pop();
            }
            other => out.push(other.as_os_str()),
        }
    }
    out
}

fn resolve_abs_path(path_u8: &str, default_ext: &str) -> String {
    let with_ext = ensure_default_ext(path_u8, default_ext);
    let p = PathBuf::from(&with_ext);
    let abs = if p.is_absolute() {
        p
    } else if let Ok(cwd) = std::env::current_dir() {
        cwd.join(p)
    } else {
        p
    };
    normalize_lexical(&abs).to_string_lossy().into_owned()
}

fn stem_name_u8(path_u8: &str) -> String {
    Path::new(path_u8)
        .file_stem()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_default()
}

fn resolve_index_path(db_path: &str, name: &str) -> String {
    let with_extension = ensure_default_ext(name, "ENX");
    let path = Path::new(&with_extension);
    if path.is_absolute() {
        resolve_abs_path(&with_extension, "ENX")
    } else {
        let path = Path::new(db_path).with_file_name(path);
        resolve_abs_path(&path.to_string_lossy(), "ENX")
    }
}

fn parent_dir_u8(path_u8: &str) -> String {
    Path::new(path_u8)
        .parent()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_default()
}

fn is_valid_name(name: &str, max_bytes: usize) -> bool {
    let bytes = name.as_bytes();
    if bytes.is_empty() || bytes.len() > max_bytes {
        return false;
    }
    let c0 = bytes[0];
    if c0 < 0x80 && !(c0.is_ascii_alphabetic() || c0 == b'_') {
        return false;
    }
    for &c in bytes {
        if c < 0x80 && !(c.is_ascii_alphanumeric() || c == b'_') {
            return false;
        }
    }
    true
}

// 7. Field Metadata, Value Formatting & SDT_STATEMENT Evaluation

#[derive(Clone, Debug)]
pub struct CreateFieldInf {
    pub name: String,
    pub field_type: i32,
    pub width: i32,
}

#[derive(Clone)]
pub struct FieldInf {
    pub name: [u8; UTF8_FIELD_NAME_BYTES],
    pub field_type: i32,
    pub offset: i32,
    pub width: i32,
    pub reserved: [u8; 40],
}

impl Default for FieldInf {
    fn default() -> Self {
        Self {
            name: [0u8; UTF8_FIELD_NAME_BYTES],
            field_type: 0,
            offset: 0,
            width: 0,
            reserved: [0u8; 40],
        }
    }
}

impl FieldInf {
    const BYTE_SIZE: usize = 72;

    pub fn name_str(&self) -> &str {
        cstr_slice(&self.name)
    }

    fn from_bytes(b: &[u8], version: u32) -> Self {
        let mut f = Self::default();
        f.name[..LEGACY_FIELD_NAME_BYTES].copy_from_slice(&b[..LEGACY_FIELD_NAME_BYTES]);
        if version >= EDB_VERSION {
            // Version 1.1 extends the name into the first 12 reserved bytes.
            f.name[LEGACY_FIELD_NAME_BYTES..].copy_from_slice(&b[32..44]);
        }
        f.field_type = rd_i32(b, 20);
        f.offset = rd_i32(b, 24);
        f.width = rd_i32(b, 28);
        f.reserved.copy_from_slice(&b[32..72]);
        f
    }

    fn to_bytes(&self) -> [u8; 72] {
        let mut b = [0u8; 72];
        b[..LEGACY_FIELD_NAME_BYTES].copy_from_slice(&self.name[..LEGACY_FIELD_NAME_BYTES]);
        wr_i32(&mut b, 20, self.field_type);
        wr_i32(&mut b, 24, self.offset);
        wr_i32(&mut b, 28, self.width);
        b[32..72].copy_from_slice(&self.reserved);
        b[32..44].copy_from_slice(&self.name[LEGACY_FIELD_NAME_BYTES..]);
        b
    }
}

pub fn compare_field_bytes(fi: &FieldInf, a: &[u8], b: &[u8]) -> Ordering {
    match fi.field_type {
        1 => a.first().copied().unwrap_or(0).cmp(&b.first().copied().unwrap_or(0)),
        2 if a.len() >= 2 && b.len() >= 2 => rd_i16(a, 0).cmp(&rd_i16(b, 0)),
        3 if a.len() >= 4 && b.len() >= 4 => rd_i32(a, 0).cmp(&rd_i32(b, 0)),
        4 if a.len() >= 8 && b.len() >= 8 => rd_i64(a, 0).cmp(&rd_i64(b, 0)),
        5 if a.len() >= 4 && b.len() >= 4 => {
            let va = rd_f32(a, 0);
            let vb = rd_f32(b, 0);
            va.partial_cmp(&vb).unwrap_or(Ordering::Equal)
        }
        6 if a.len() >= 8 && b.len() >= 8 => {
            let va = rd_f64(a, 0);
            let vb = rd_f64(b, 0);
            va.partial_cmp(&vb).unwrap_or(Ordering::Equal)
        }
        7 => (a.first().copied().unwrap_or(0) != 0).cmp(&(b.first().copied().unwrap_or(0) != 0)),
        8 if a.len() >= 8 && b.len() >= 8 => {
            let la = datetime::ole_to_linear(rd_f64(a, 0));
            let lb = datetime::ole_to_linear(rd_f64(b, 0));
            la.partial_cmp(&lb).unwrap_or(Ordering::Equal)
        }
        9 if a.len() >= 4 && b.len() >= 4 => rd_u32(a, 0).cmp(&rd_u32(b, 0)),
        10 | 12 => a.cmp(b),
        _ => Ordering::Equal,
    }
}

pub fn arg_to_text(arg: &MDataInf) -> String {
    let slot = value::copy_slot(arg);
    let is_ary = value::is_array_dt(slot.dt_data_type);
    let dt = value::base_data_type(slot.dt_data_type);

    if (is_ary && value::is_numeric_type(dt)) || (!is_ary && dt == SDT_BIN) {
        unsafe {
            let raw = if is_ary {
                slot.value.ary_data
            } else {
                slot.value.bin_ptr as *mut c_void
            };
            let Some(hdr) = value::parse_array_header(raw) else {
                return String::new();
            };
            let byte_len = if dt == SDT_BIN {
                hdr.total_elems
            } else {
                hdr.total_elems.saturating_mul(value::sys_data_type_size(dt))
            };
            let slice = core::slice::from_raw_parts(hdr.data_ptr, byte_len);
            let actual = slice.iter().position(|&c| c == 0).unwrap_or(slice.len());
            return String::from_utf8_lossy(&slice[..actual]).into_owned();
        }
    }
    if is_ary {
        return String::new();
    }
    unsafe {
        let v = slot.value;
        match dt {
            SDT_TEXT => value::read_text_lossy(&slot),
            SDT_BOOL => {
                if v.bool_val != 0 {
                    "真".to_owned()
                } else {
                    "假".to_owned()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(v.date_val, 1),
            SDT_BYTE => v.byte_val.to_string(),
            SDT_SHORT => v.short_val.to_string(),
            SDT_UINT16 => v.uint16_val.to_string(),
            SDT_INT => v.int_val.to_string(),
            SDT_UINT32 => v.uint_val.to_string(),
            SDT_INT64 => v.int64_val.to_string(),
            SDT_UINT64 => v.uint64_val.to_string(),
            SDT_INT_PTR => v.intptr_val.to_string(),
            SDT_PTR => v.uintptr_val.to_string(),
            SDT_FLOAT => value::float_to_text(v.float_val),
            SDT_DOUBLE => value::double_to_text(v.double_val),
            SDT_SUB_PTR => v.sub_code_adr.to_string(),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(v.compound_data),
            _ => String::new(),
        }
    }
}

/// The caller supplies a live callback and its capture frame for the duration of evaluation.
unsafe fn call_statement_thunk(statement: edk::abi::StatementCallData) -> (i64, DataType) {
    if statement.sub_code_adr == 0 {
        return (0, SDT_NULL);
    }
    let evaluate: edk::abi::PfnStatementEval = core::mem::transmute(statement.sub_code_adr);
    let mut result_type = SDT_NULL;
    let value = evaluate(statement.sub_ebp as *mut c_void, &mut result_type);
    (value, result_type)
}

#[derive(Clone, Default)]
pub struct CalcVal {
    pub data_type: DataType,
    pub raw_i64: i64,
    pub text: String,
    pub bin: Vec<u8>,
}

impl CalcVal {
    pub fn as_f64(&self) -> f64 {
        match self.data_type {
            SDT_BYTE => (self.raw_i64 as u8) as f64,
            SDT_SHORT => (self.raw_i64 as i16) as f64,
            SDT_UINT16 => (self.raw_i64 as u16) as f64,
            SDT_INT => (self.raw_i64 as i32) as f64,
            SDT_UINT32 => (self.raw_i64 as u32) as f64,
            SDT_INT64 => self.raw_i64 as f64,
            SDT_UINT64 => (self.raw_i64 as u64) as f64,
            SDT_FLOAT => f32::from_bits(self.raw_i64 as u32) as f64,
            SDT_DOUBLE | SDT_DATE_TIME => f64::from_bits(self.raw_i64 as u64),
            SDT_BOOL => {
                if (self.raw_i64 as i32) != 0 {
                    1.0
                } else {
                    0.0
                }
            }
            SDT_TEXT => value::parse_text_to_f64(&self.text),
            _ => 0.0,
        }
    }

    pub fn as_i64(&self) -> i64 {
        match self.data_type {
            SDT_BYTE => (self.raw_i64 as u8) as i64,
            SDT_SHORT => (self.raw_i64 as i16) as i64,
            SDT_UINT16 => (self.raw_i64 as u16) as i64,
            SDT_INT => (self.raw_i64 as i32) as i64,
            SDT_UINT32 => (self.raw_i64 as u32) as i64,
            SDT_INT64 | SDT_UINT64 => self.raw_i64,
            SDT_FLOAT => f32::from_bits(self.raw_i64 as u32) as i64,
            SDT_DOUBLE | SDT_DATE_TIME => f64::from_bits(self.raw_i64 as u64) as i64,
            SDT_BOOL => {
                if (self.raw_i64 as i32) != 0 {
                    1
                } else {
                    0
                }
            }
            SDT_TEXT => value::parse_text_to_i64(&self.text),
            _ => 0,
        }
    }

    pub fn as_text(&self) -> String {
        match self.data_type {
            SDT_TEXT => self.text.clone(),
            SDT_BIN => {
                let end = self.bin.iter().position(|&c| c == 0).unwrap_or(self.bin.len());
                String::from_utf8_lossy(&self.bin[..end]).into_owned()
            }
            SDT_BOOL => {
                if (self.raw_i64 as i32) != 0 {
                    "真".to_owned()
                } else {
                    "假".to_owned()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(f64::from_bits(self.raw_i64 as u64), 1),
            SDT_FLOAT => value::float_to_text(f32::from_bits(self.raw_i64 as u32)),
            SDT_DOUBLE => value::double_to_text(f64::from_bits(self.raw_i64 as u64)),
            SDT_BYTE => (self.raw_i64 as u8).to_string(),
            SDT_SHORT => (self.raw_i64 as i16).to_string(),
            SDT_UINT16 => (self.raw_i64 as u16).to_string(),
            SDT_INT => (self.raw_i64 as i32).to_string(),
            SDT_UINT32 => (self.raw_i64 as u32).to_string(),
            SDT_INT64 => self.raw_i64.to_string(),
            SDT_UINT64 => (self.raw_i64 as u64).to_string(),
            _ => String::new(),
        }
    }
}

/// Evaluates an optional `SDT_STATEMENT` / `SDT_BOOL` filter argument.
/// MUST be invoked WITHOUT holding the `Workspace` mutex!
pub fn eval_where(arg: Option<MDataInf>) -> bool {
    let Some(slot) = arg else {
        return true;
    };
    if slot.dt_data_type == SDT_NULL {
        return true;
    }
    unsafe {
        if slot.dt_data_type == SDT_BOOL {
            return slot.value.bool_val != 0;
        }
        if slot.dt_data_type == SDT_STATEMENT {
            let (v, rt) = call_statement_thunk(slot.value.statement);
            if rt == SDT_BOOL {
                return (v as u32) != 0;
            }
            if rt == SDT_TEXT || rt == SDT_BIN {
                edk::host::free((v as usize) as *mut c_void);
            }
            return false;
        }
    }
    false
}

/// Evaluates a value or `SDT_STATEMENT` calculation argument.
/// MUST be invoked WITHOUT holding the `Workspace` mutex!
pub fn eval_calc(arg: Option<MDataInf>) -> Option<CalcVal> {
    let slot = arg?;
    if slot.dt_data_type == SDT_NULL {
        return None;
    }
    let mut out = CalcVal::default();
    unsafe {
        if slot.dt_data_type == SDT_STATEMENT {
            let (v, rt) = call_statement_thunk(slot.value.statement);
            out.data_type = rt;
            if rt == SDT_TEXT {
                let p = (v as usize) as *mut c_char;
                if !p.is_null() {
                    out.text = CStr::from_ptr(p).to_string_lossy().into_owned();
                    edk::host::free(p as *mut c_void);
                }
            } else if rt == SDT_BIN {
                let p = (v as usize) as *mut u8;
                if !p.is_null() {
                    out.bin = edk::marshal::bin_to_slice(p).to_vec();
                    edk::host::free(p as *mut c_void);
                }
            } else {
                out.raw_i64 = v;
            }
            return Some(out);
        }
        out.data_type = slot.dt_data_type;
        if slot.dt_data_type == SDT_TEXT {
            out.text = value::read_text_lossy(&slot);
        } else if slot.dt_data_type == SDT_BIN {
            out.bin = value::read_bytes(&slot).to_vec();
        } else {
            out.raw_i64 = slot.value.int64_val;
        }
    }
    Some(out)
}

pub fn show_password_dialog(attempts: i32) -> Option<String> {
    #[cfg(all(windows, not(feature = "ert")))]
    {
        ui_dialogs::show_password_dialog(attempts)
    }
    #[cfg(any(not(windows), feature = "ert"))]
    {
        let _ = attempts;
        None
    }
}

pub fn show_edit_dialog(title: &str, flags: u32, field_indices: &[usize]) {
    #[cfg(all(windows, not(feature = "ert")))]
    {
        ui_dialogs::show_edit_dialog(title, flags, field_indices);
    }
    #[cfg(any(not(windows), feature = "ert"))]
    {
        let _ = (title, flags, field_indices);
    }
}
