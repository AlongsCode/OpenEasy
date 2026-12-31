//! Safe `MDataInf` readers/writers, multi-D Easy Language array header helpers,
//! numeric/Chinese formatting, and thread-safe PRNG for `ert`.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::sync::{Mutex, OnceLock};
use std::time::{SystemTime, UNIX_EPOCH};

use edk::abi::{
    Byte, DataType, MDataInf, MDataValue, DT_IS_ARY, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE,
    SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL, SDT_PTR,
    SDT_SHORT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

use crate::runtime::datetime;

// 1. DataType Classification & Size Helpers

#[inline]
pub const fn base_data_type(dt: DataType) -> DataType {
    dt & !DT_IS_ARY
}

#[inline]
pub const fn is_array_dt(dt: DataType) -> bool {
    (dt & DT_IS_ARY) != 0
}

#[inline]
pub const fn is_numeric_type(dt: DataType) -> bool {
    matches!(
        base_data_type(dt),
        SDT_BYTE
            | SDT_SHORT
            | SDT_INT
            | SDT_INT64
            | SDT_UINT16
            | SDT_UINT32
            | SDT_UINT64
            | SDT_INT_PTR
            | SDT_PTR
            | SDT_FLOAT
            | SDT_DOUBLE
    )
}

#[inline]
pub const fn sys_data_type_size(dt: DataType) -> usize {
    match base_data_type(dt) {
        SDT_BYTE => 1,
        SDT_SHORT | SDT_UINT16 => 2,
        SDT_INT | SDT_UINT32 | SDT_FLOAT | SDT_BOOL => 4,
        SDT_INT64 | SDT_UINT64 | SDT_DOUBLE | SDT_DATE_TIME => 8,
        SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => core::mem::size_of::<usize>(),
        SDT_TEXT | SDT_BIN => core::mem::size_of::<*mut c_void>(),
        _ => 0,
    }
}

#[inline]
pub const fn sys_primitive_byte_size(dt: DataType) -> usize {
    match base_data_type(dt) {
        SDT_BYTE => 1,
        SDT_SHORT | SDT_UINT16 => 2,
        SDT_INT | SDT_UINT32 | SDT_FLOAT | SDT_BOOL => 4,
        SDT_INT64 | SDT_UINT64 | SDT_DOUBLE | SDT_DATE_TIME => 8,
        SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => core::mem::size_of::<usize>(),
        _ => 0,
    }
}

// 2. Fullwidth Normalization & Loose Numeric Text Parsing (UTF-8)

/// Normalizes fullwidth ASCII characters (`U+FF01..=U+FF5E`) and ideographic
/// space (`U+3000`) to halfwidth ASCII.
pub fn to_halfwidth(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        let u = ch as u32;
        if u == 0x3000 {
            out.push(' ');
        } else if (0xFF01..=0xFF5E).contains(&u) {
            out.push(char::from_u32(u - 0xFEE0).unwrap_or(ch));
        } else {
            out.push(ch);
        }
    }
    out
}

/// Converts ASCII (`0x21..=0x7E`) and space (`0x20`) to fullwidth equivalents.
pub fn to_fullwidth(s: &str) -> String {
    let mut out = String::with_capacity(s.len() * 2);
    for ch in s.chars() {
        let u = ch as u32;
        if u == 0x20 {
            out.push('\u{3000}');
        } else if (0x21..=0x7E).contains(&u) {
            out.push(char::from_u32(u + 0xFEE0).unwrap_or(ch));
        } else {
            out.push(ch);
        }
    }
    out
}

/// Parses a C `strtod`-compatible prefix after normalizing fullwidth digits.
pub fn parse_text_to_f64(s: &str) -> f64 {
    if s.is_empty() {
        return 0.0;
    }
    let norm = to_halfwidth(s);
    let trimmed = norm.trim_start();
    if trimmed.is_empty() {
        return 0.0;
    }
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    if i < bytes.len() && (bytes[i] == b'+' || bytes[i] == b'-') {
        i += 1;
    }
    let mut has_digits = false;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        has_digits = true;
        i += 1;
    }
    if i < bytes.len() && bytes[i] == b'.' {
        i += 1;
        while i < bytes.len() && bytes[i].is_ascii_digit() {
            has_digits = true;
            i += 1;
        }
    }
    if !has_digits {
        return 0.0;
    }
    let mantissa_end = i;
    if i < bytes.len() && (bytes[i] == b'e' || bytes[i] == b'E') {
        let mut j = i + 1;
        if j < bytes.len() && (bytes[j] == b'+' || bytes[j] == b'-') {
            j += 1;
        }
        let exp_start = j;
        while j < bytes.len() && bytes[j].is_ascii_digit() {
            j += 1;
        }
        if j > exp_start {
            i = j;
        } else {
            i = mantissa_end;
        }
    }
    trimmed[..i].parse::<f64>().unwrap_or(0.0)
}

/// Parses a C `strtoll(..., 10)`-compatible prefix after normalizing fullwidth digits.
pub fn parse_text_to_i64(s: &str) -> i64 {
    if s.is_empty() {
        return 0;
    }
    let norm = to_halfwidth(s);
    let trimmed = norm.trim_start();
    if trimmed.is_empty() {
        return 0;
    }
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    let mut neg = false;
    if bytes[i] == b'+' {
        i += 1;
    } else if bytes[i] == b'-' {
        neg = true;
        i += 1;
    }
    let start = i;
    let mut acc: u64 = 0;
    while i < bytes.len() && bytes[i].is_ascii_digit() {
        let d = (bytes[i] - b'0') as u64;
        acc = acc.saturating_mul(10).saturating_add(d);
        i += 1;
    }
    if i == start {
        return 0;
    }
    if neg {
        if acc >= (i64::MAX as u64) + 1 {
            i64::MIN
        } else {
            -(acc as i64)
        }
    } else if acc >= i64::MAX as u64 {
        i64::MAX
    } else {
        acc as i64
    }
}

// 3. Safe MDataInf Readers

#[inline]
pub fn copy_slot(arg: &MDataInf) -> MDataInf {
    unsafe { ptr::read_unaligned(arg as *const MDataInf) }
}

#[inline]
pub fn arg_at(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx).map(copy_slot)
}

#[inline]
pub fn arg_type(arg: &MDataInf) -> DataType {
    let slot = copy_slot(arg);
    slot.dt_data_type
}

#[inline]
pub fn is_empty_arg(args: &[MDataInf], idx: usize) -> bool {
    match arg_at(args, idx) {
        None => true,
        Some(slot) => slot.dt_data_type == SDT_NULL,
    }
}

#[inline]
pub fn is_array_arg(arg: &MDataInf) -> bool {
    is_array_dt(arg_type(arg))
}

#[inline]
pub unsafe fn read_text_bytes<'a>(arg: &MDataInf) -> &'a [u8] {
    let slot = copy_slot(arg);
    if slot.dt_data_type != SDT_TEXT {
        return &[];
    }
    let p = slot.value.text_ptr;
    if p.is_null() {
        &[]
    } else {
        CStr::from_ptr(p).to_bytes()
    }
}

#[inline]
pub unsafe fn read_text<'a>(arg: &MDataInf) -> &'a str {
    let slot = copy_slot(arg);
    if slot.dt_data_type != SDT_TEXT {
        return "";
    }
    let p = slot.value.text_ptr;
    if p.is_null() {
        ""
    } else {
        CStr::from_ptr(p).to_str().unwrap_or("")
    }
}

#[inline]
pub fn read_text_lossy(arg: &MDataInf) -> String {
    let slot = copy_slot(arg);
    if slot.dt_data_type != SDT_TEXT {
        return String::new();
    }
    unsafe {
        let p = slot.value.text_ptr;
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

#[inline]
pub unsafe fn read_bytes<'a>(arg: &MDataInf) -> &'a [u8] {
    let slot = copy_slot(arg);
    if slot.dt_data_type != SDT_BIN {
        return &[];
    }
    edk::marshal::bin_to_slice(slot.value.bin_ptr)
}

#[inline]
pub fn read_numeric_f64(arg: &MDataInf) -> f64 {
    let slot = copy_slot(arg);
    unsafe {
        match slot.dt_data_type {
            SDT_TEXT => parse_text_to_f64(read_text(&slot)),
            SDT_BOOL => {
                if slot.value.bool_val != 0 {
                    1.0
                } else {
                    0.0
                }
            }
            SDT_SUB_PTR => slot.value.sub_code_adr as f64,
            SDT_BYTE => slot.value.byte_val as f64,
            SDT_UINT16 => slot.value.uint16_val as f64,
            SDT_UINT32 => slot.value.uint_val as f64,
            SDT_UINT64 => slot.value.uint64_val as f64,
            SDT_SHORT => slot.value.short_val as f64,
            SDT_INT => slot.value.int_val as f64,
            SDT_INT64 => slot.value.int64_val as f64,
            SDT_INT_PTR => slot.value.intptr_val as f64,
            SDT_PTR => slot.value.uintptr_val as f64,
            SDT_FLOAT => slot.value.float_val as f64,
            SDT_DOUBLE => slot.value.double_val,
            SDT_DATE_TIME => slot.value.date_val,
            _ => 0.0,
        }
    }
}

#[inline]
pub fn read_i64(arg: &MDataInf) -> i64 {
    let slot = copy_slot(arg);
    unsafe {
        match slot.dt_data_type {
            SDT_TEXT => parse_text_to_i64(read_text(&slot)),
            SDT_BOOL => {
                if slot.value.bool_val != 0 {
                    1
                } else {
                    0
                }
            }
            SDT_SUB_PTR => slot.value.sub_code_adr as i64,
            SDT_BYTE => slot.value.byte_val as i64,
            SDT_UINT16 => slot.value.uint16_val as i64,
            SDT_UINT32 => slot.value.uint_val as i64,
            SDT_UINT64 => slot.value.uint64_val as i64,
            SDT_SHORT => slot.value.short_val as i64,
            SDT_INT => slot.value.int_val as i64,
            SDT_INT64 => slot.value.int64_val,
            SDT_INT_PTR => slot.value.intptr_val as i64,
            SDT_PTR => slot.value.uintptr_val as i64,
            SDT_FLOAT => slot.value.float_val as i64,
            SDT_DOUBLE => slot.value.double_val as i64,
            SDT_DATE_TIME => slot.value.date_val as i64,
            _ => 0,
        }
    }
}

#[inline]
pub fn read_i32(arg: &MDataInf) -> i32 {
    read_i64(arg) as i32
}

#[inline]
pub fn read_bool(arg: &MDataInf) -> bool {
    let slot = copy_slot(arg);
    unsafe {
        match slot.dt_data_type {
            SDT_BOOL => slot.value.bool_val != 0,
            SDT_TEXT => !read_text(&slot).is_empty(),
            _ => read_i64(&slot) != 0,
        }
    }
}

#[inline]
pub fn read_date(arg: &MDataInf) -> f64 {
    let slot = copy_slot(arg);
    unsafe {
        match slot.dt_data_type {
            SDT_DATE_TIME => slot.value.date_val,
            SDT_TEXT => datetime::parse_datetime_utf8(read_text(&slot))
                .unwrap_or(datetime::MIN_OLE_DATE),
            _ => read_numeric_f64(&slot),
        }
    }
}

#[inline]
pub fn arg_f64(args: &[MDataInf], idx: usize, default: f64) -> f64 {
    match arg_at(args, idx) {
        Some(s) if s.dt_data_type != SDT_NULL => read_numeric_f64(&s),
        _ => default,
    }
}

#[inline]
pub fn arg_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    match arg_at(args, idx) {
        Some(s) if s.dt_data_type != SDT_NULL => read_i64(&s),
        _ => default,
    }
}

#[inline]
pub fn arg_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    match arg_at(args, idx) {
        Some(s) if s.dt_data_type != SDT_NULL => read_i32(&s),
        _ => default,
    }
}

#[inline]
pub fn arg_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    match arg_at(args, idx) {
        Some(s) if s.dt_data_type != SDT_NULL => read_bool(&s),
        _ => default,
    }
}

#[inline]
pub fn arg_text<'a>(args: &'a [MDataInf], idx: usize) -> &'a str {
    match args.get(idx) {
        Some(a) => unsafe { read_text(a) },
        None => "",
    }
}

#[inline]
pub fn arg_text_bytes<'a>(args: &'a [MDataInf], idx: usize) -> &'a [u8] {
    match args.get(idx) {
        Some(a) => unsafe { read_text_bytes(a) },
        None => &[],
    }
}

#[inline]
pub fn arg_bytes<'a>(args: &'a [MDataInf], idx: usize) -> &'a [u8] {
    match args.get(idx) {
        Some(a) => unsafe { read_bytes(a) },
        None => &[],
    }
}

// 4. Safe MDataInf Return Writers

#[inline]
pub fn write_null(ret: *mut MDataInf) {
    if !ret.is_null() {
        unsafe { ptr::write_unaligned(ret, MDataInf::zeroed()) };
    }
}

#[inline]
fn write_slot(ret: *mut MDataInf, dt: DataType, val: MDataValue) {
    if !ret.is_null() {
        let out = MDataInf {
            value: val,
            dt_data_type: dt,
        };
        unsafe { ptr::write_unaligned(ret, out) };
    }
}

#[inline]
pub fn write_byte(ret: *mut MDataInf, v: u8) {
    let mut val = MDataValue::zeroed();
    val.byte_val = v;
    write_slot(ret, SDT_BYTE, val);
}

#[inline]
pub fn write_short(ret: *mut MDataInf, v: i16) {
    let mut val = MDataValue::zeroed();
    val.short_val = v;
    write_slot(ret, SDT_SHORT, val);
}

#[inline]
pub fn write_int(ret: *mut MDataInf, v: i32) {
    let mut val = MDataValue::zeroed();
    val.int_val = v;
    write_slot(ret, SDT_INT, val);
}

#[inline]
pub fn write_int64(ret: *mut MDataInf, v: i64) {
    let mut val = MDataValue::zeroed();
    val.int64_val = v;
    write_slot(ret, SDT_INT64, val);
}

#[inline]
pub fn write_uint16(ret: *mut MDataInf, v: u16) {
    let mut val = MDataValue::zeroed();
    val.uint16_val = v;
    write_slot(ret, SDT_UINT16, val);
}

#[inline]
pub fn write_uint32(ret: *mut MDataInf, v: u32) {
    let mut val = MDataValue::zeroed();
    val.uint_val = v;
    write_slot(ret, SDT_UINT32, val);
}

#[inline]
pub fn write_uint64(ret: *mut MDataInf, v: u64) {
    let mut val = MDataValue::zeroed();
    val.uint64_val = v;
    write_slot(ret, SDT_UINT64, val);
}

#[inline]
pub fn write_intptr(ret: *mut MDataInf, v: isize) {
    let mut val = MDataValue::zeroed();
    val.intptr_val = v;
    write_slot(ret, SDT_INT_PTR, val);
}

#[inline]
pub fn write_uintptr(ret: *mut MDataInf, v: usize) {
    let mut val = MDataValue::zeroed();
    val.uintptr_val = v;
    write_slot(ret, SDT_PTR, val);
}

#[inline]
pub fn write_float(ret: *mut MDataInf, v: f32) {
    let mut val = MDataValue::zeroed();
    val.float_val = v;
    write_slot(ret, SDT_FLOAT, val);
}

#[inline]
pub fn write_double(ret: *mut MDataInf, v: f64) {
    let mut val = MDataValue::zeroed();
    val.double_val = v;
    write_slot(ret, SDT_DOUBLE, val);
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    let mut val = MDataValue::zeroed();
    val.bool_val = if v { 1 } else { 0 };
    write_slot(ret, SDT_BOOL, val);
}

#[inline]
pub fn write_date(ret: *mut MDataInf, v: f64) {
    let mut val = MDataValue::zeroed();
    val.date_val = v;
    write_slot(ret, SDT_DATE_TIME, val);
}

#[inline]
pub fn write_text(ret: *mut MDataInf, s: &str) {
    let mut val = MDataValue::zeroed();
    val.text_ptr = edk::host::clone_text(s);
    write_slot(ret, SDT_TEXT, val);
}

#[inline]
pub fn write_bytes(ret: *mut MDataInf, data: &[u8]) {
    let mut val = MDataValue::zeroed();
    val.bin_ptr = edk::host::clone_bin(data);
    write_slot(ret, SDT_BIN, val);
}

#[inline]
pub fn write_array_raw(ret: *mut MDataInf, elem_dt: DataType, ary_ptr: *mut c_void) {
    let mut val = MDataValue::zeroed();
    val.ary_data = ary_ptr;
    write_slot(ret, base_data_type(elem_dt) | DT_IS_ARY, val);
}

/// Deep-copies `src` into `*ret` (cloning `SDT_TEXT` and `SDT_BIN` through host allocator).
pub fn write_mdata_copy(ret: *mut MDataInf, src: &MDataInf) {
    if ret.is_null() {
        return;
    }
    let slot = copy_slot(src);
    unsafe {
        match slot.dt_data_type {
            SDT_TEXT => write_text(ret, read_text(&slot)),
            SDT_BIN => write_bytes(ret, read_bytes(&slot)),
            _ => ptr::write_unaligned(ret, slot),
        }
    }
}

// 5. ByRef Writers (for `AS_RECEIVE_VAR` / `AS_RECEIVE_VAR_ARRAY` slots)

#[inline]
pub fn write_byref_byte(arg: &MDataInf, v: u8) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_byte.is_null() {
            *slot.value.p_byte = v;
        }
    }
}

#[inline]
pub fn write_byref_short(arg: &MDataInf, v: i16) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_short.is_null() {
            *slot.value.p_short = v;
        }
    }
}

#[inline]
pub fn write_byref_int(arg: &MDataInf, v: i32) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_int.is_null() {
            *slot.value.p_int = v;
        }
    }
}

#[inline]
pub fn write_byref_int64(arg: &MDataInf, v: i64) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_int64.is_null() {
            *slot.value.p_int64 = v;
        }
    }
}

#[inline]
pub fn write_byref_float(arg: &MDataInf, v: f32) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_float.is_null() {
            *slot.value.p_float = v;
        }
    }
}

#[inline]
pub fn write_byref_double(arg: &MDataInf, v: f64) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_double.is_null() {
            *slot.value.p_double = v;
        }
    }
}

#[inline]
pub fn write_byref_bool(arg: &MDataInf, v: bool) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_bool.is_null() {
            *slot.value.p_bool = if v { 1 } else { 0 };
        }
    }
}

#[inline]
pub fn write_byref_date(arg: &MDataInf, v: f64) {
    let slot = copy_slot(arg);
    unsafe {
        if !slot.value.p_date.is_null() {
            *slot.value.p_date = v;
        }
    }
}

#[inline]
pub fn write_byref_text(arg: &MDataInf, s: &str) {
    let slot = copy_slot(arg);
    unsafe {
        let pp = slot.value.pp_text;
        if !pp.is_null() {
            if !(*pp).is_null() {
                edk::host::free(*pp as *mut c_void);
            }
            *pp = edk::host::clone_text(s);
        }
    }
}

#[inline]
pub fn write_byref_bytes(arg: &MDataInf, data: &[u8]) {
    let slot = copy_slot(arg);
    unsafe {
        let pp = slot.value.pp_bin;
        if !pp.is_null() {
            if !(*pp).is_null() {
                edk::host::free(*pp as *mut c_void);
            }
            *pp = edk::host::clone_bin(data);
        }
    }
}

/// Reads the raw Easy Language array buffer pointer from an `AS_RECEIVE_VAR_ARRAY`
/// (`pp_ary_data`) argument slot.
#[inline]
pub unsafe fn read_var_array_ptr(arg: &MDataInf) -> *mut c_void {
    let slot = copy_slot(arg);
    let pp = slot.value.pp_ary_data;
    if pp.is_null() {
        ptr::null_mut()
    } else {
        *pp
    }
}

/// Replaces the array buffer pointer stored in an `AS_RECEIVE_VAR_ARRAY` slot.
#[inline]
pub unsafe fn write_var_array_ptr(arg: &MDataInf, new_ptr: *mut c_void) {
    let slot = copy_slot(arg);
    let pp = slot.value.pp_ary_data;
    if !pp.is_null() {
        *pp = new_ptr;
    }
}

/// Reads the raw Easy Language array buffer pointer from an `AS_RECEIVE_ARRAY_DATA`
/// (`ary_data`) argument slot.
#[inline]
pub fn read_array_data_ptr(arg: &MDataInf) -> *mut c_void {
    let slot = copy_slot(arg);
    unsafe { slot.value.ary_data }
}

// 6. Multi-D Easy Language Array Header Helpers
//    Layout: [dims: i32, dim0: i32, ..., dim_{dims-1}: i32, element_bytes...]

#[derive(Clone, Debug)]
pub struct ArrayHeader {
    pub dims: Vec<i32>,
    pub total_elems: usize,
    pub data_ptr: *mut u8,
}

/// Parses an Easy Language multi-dimensional array header safely.
pub unsafe fn parse_array_header(ary_ptr: *mut c_void) -> Option<ArrayHeader> {
    if ary_ptr.is_null() {
        return None;
    }
    let raw = ary_ptr as *mut i32;
    let dims_count = ptr::read_unaligned(raw);
    if !(1..=64).contains(&dims_count) {
        return None;
    }
    let mut dims = Vec::with_capacity(dims_count as usize);
    let mut total: usize = 1;
    for d in 0..(dims_count as usize) {
        let len = ptr::read_unaligned(raw.add(1 + d));
        if len < 0 {
            return None;
        }
        dims.push(len);
        total = total.checked_mul(len as usize)?;
    }
    let data_ptr = raw.add(1 + dims_count as usize) as *mut u8;
    Some(ArrayHeader {
        dims,
        total_elems: total,
        data_ptr,
    })
}

/// Allocates a zero-initialized Easy Language multi-dimensional array buffer
/// via `edk::host::alloc`. Returns `(ary_ptr, data_ptr)`.
pub fn alloc_array_raw(dims: &[i32], elem_size: usize) -> (*mut c_void, *mut u8) {
    let dim_count = dims.len();
    if dim_count == 0 {
        return (ptr::null_mut(), ptr::null_mut());
    }
    let mut total: usize = 1;
    for &d in dims {
        if d < 0 {
            return (ptr::null_mut(), ptr::null_mut());
        }
        total = match total.checked_mul(d as usize) {
            Some(v) => v,
            None => return (ptr::null_mut(), ptr::null_mut()),
        };
    }
    let header_bytes = (1 + dim_count) * 4;
    let payload_bytes = match total.checked_mul(elem_size) {
        Some(v) => v,
        None => return (ptr::null_mut(), ptr::null_mut()),
    };
    let total_bytes = header_bytes + payload_bytes;
    let buf = edk::host::alloc(total_bytes.max(header_bytes));
    if buf.is_null() {
        return (ptr::null_mut(), ptr::null_mut());
    }
    unsafe {
        ptr::write_bytes(buf as *mut u8, 0, total_bytes);
        let hdr = buf as *mut i32;
        ptr::write_unaligned(hdr, dim_count as i32);
        for (i, &d) in dims.iter().enumerate() {
            ptr::write_unaligned(hdr.add(1 + i), d);
        }
        let data_ptr = (buf as *mut u8).add(header_bytes);
        (buf, data_ptr)
    }
}

/// Frees inner owned pointers (`SDT_TEXT`/`SDT_BIN`) inside an array buffer and then
/// frees the array buffer itself via `edk::host::free`.
pub unsafe fn free_array_and_elements(ary_ptr: *mut c_void, elem_dt: DataType) {
    if ary_ptr.is_null() {
        return;
    }
    let base = base_data_type(elem_dt);
    if base == SDT_TEXT || base == SDT_BIN {
        if let Some(hdr) = parse_array_header(ary_ptr) {
            let ptrs = hdr.data_ptr as *mut *mut c_void;
            for i in 0..hdr.total_elems {
                let elem_p = ptr::read_unaligned(ptrs.add(i));
                if !elem_p.is_null() {
                    edk::host::free(elem_p);
                }
            }
        }
    }
    edk::host::free(ary_ptr);
}

/// Clones a single array element from `src_elem` to `dst_elem` (deep-cloning `SDT_TEXT`/`SDT_BIN`).
pub unsafe fn clone_array_element(
    dst_elem: *mut u8,
    src_elem: *const u8,
    elem_dt: DataType,
    elem_size: usize,
) {
    let base = base_data_type(elem_dt);
    if base == SDT_TEXT {
        let p = ptr::read_unaligned(src_elem as *const *const c_char);
        let cloned = if p.is_null() {
            ptr::null_mut()
        } else {
            let s = CStr::from_ptr(p).to_string_lossy();
            edk::host::clone_text(&s)
        };
        ptr::write_unaligned(dst_elem as *mut *mut c_char, cloned);
    } else if base == SDT_BIN {
        let p = ptr::read_unaligned(src_elem as *const *const Byte);
        let cloned = if p.is_null() {
            ptr::null_mut()
        } else {
            let slice = edk::marshal::bin_to_slice(p);
            edk::host::clone_bin(slice)
        };
        ptr::write_unaligned(dst_elem as *mut *mut Byte, cloned);
    } else if elem_size > 0 {
        ptr::copy_nonoverlapping(src_elem, dst_elem, elem_size);
    }
}

// 7. Numeric Rounding, Decimal Formatting & Chinese Uppercase / RMB (UTF-8)

#[inline]
pub fn process_double(db: f64) -> f64 {
    let ip = db.trunc();
    let frac = (db - ip).abs();
    if frac > 0.999_999_999_999 {
        // Just above -1, truncation produces -0.0, which compares equal to 0.
        ip + db.signum()
    } else {
        db
    }
}

pub fn round_double(mut db: f64, digits: i32) -> f64 {
    if db == 0.0 || !db.is_finite() {
        return db;
    }
    let neg = db < 0.0;
    if neg {
        db = -db;
    }
    let res = if digits < 0 {
        let scale = 10.0_f64.powi(-digits);
        let scaled = db / scale;
        let ip = (scaled + 1e-12).trunc();
        let frac = (scaled + 1e-12) - ip;
        (if frac >= 0.5 { ip + 1.0 } else { ip }) * scale
    } else if digits == 0 {
        let ip = (db + 1e-12).trunc();
        let frac = (db + 1e-12) - ip;
        if frac >= 0.5 { ip + 1.0 } else { ip }
    } else {
        let scale = 10.0_f64.powi(digits);
        let scaled = db * scale;
        let ip = (scaled + 1e-12).trunc();
        let frac = (scaled + 1e-12) - ip;
        (if frac >= 0.5 { ip + 1.0 } else { ip }) / scale
    };
    if neg { -res } else { res }
}

/// Formats `f64` like C `%.12g` / `%.15g` (matching `krnln_math.hpp::double_to_text`).
pub fn double_to_text(val: f64) -> String {
    if val.is_nan() {
        return "nan".to_string();
    }
    if val.is_infinite() {
        return if val.is_sign_negative() {
            "-inf".to_string()
        } else {
            "inf".to_string()
        };
    }
    if val == 0.0 {
        return "0".to_string();
    }
    let sig = if val.abs() >= 1e-4 && val.abs() < 1e15 {
        12usize
    } else {
        15usize
    };
    format_general_g(val, sig)
}

pub fn float_to_text(val: f32) -> String {
    if val.is_nan() {
        return "nan".to_string();
    }
    if val.is_infinite() {
        return if val.is_sign_negative() {
            "-inf".to_string()
        } else {
            "inf".to_string()
        };
    }
    if val == 0.0 {
        return "0".to_string();
    }
    format_general_g(val as f64, 7)
}

/// Pure-Rust implementation of C `printf("%.*g", sig, val)`.
fn format_general_g(val: f64, sig: usize) -> String {
    let neg = val.is_sign_negative();
    let abs = val.abs();
    let prec = sig.saturating_sub(1);
    let sci = format!("{abs:.prec$e}");
    let (mant, exp_str) = match sci.split_once('e') {
        Some(p) => p,
        None => return format!("{val}"),
    };
    let exp: i32 = exp_str.parse().unwrap_or(0);

    let mut digits = String::with_capacity(sig + 2);
    for ch in mant.chars() {
        if ch.is_ascii_digit() {
            digits.push(ch);
        }
    }

    let body = if exp < -4 || exp >= sig as i32 {
        // Scientific notation: trim trailing fractional zeros
        let mut frac = digits[1..].trim_end_matches('0').to_string();
        let sign_char = if exp < 0 { '-' } else { '+' };
        let exp_abs = exp.unsigned_abs();
        if frac.is_empty() {
            format!("{}e{}{:02}", &digits[..1], sign_char, exp_abs)
        } else {
            frac.insert(0, '.');
            format!("{}{}e{}{:02}", &digits[..1], frac, sign_char, exp_abs)
        }
    } else if exp >= 0 {
        let int_len = (exp + 1) as usize;
        if int_len >= digits.len() {
            let mut s = digits;
            for _ in 0..(int_len - s.len()) {
                s.push('0');
            }
            s
        } else {
            let int_part = &digits[..int_len];
            let frac_part = digits[int_len..].trim_end_matches('0');
            if frac_part.is_empty() {
                int_part.to_string()
            } else {
                format!("{int_part}.{frac_part}")
            }
        }
    } else {
        let leading_zeros = (-exp - 1) as usize;
        let trimmed = digits.trim_end_matches('0');
        if trimmed.is_empty() {
            "0".to_string()
        } else {
            let mut s = String::with_capacity(2 + leading_zeros + trimmed.len());
            s.push_str("0.");
            for _ in 0..leading_zeros {
                s.push('0');
            }
            s.push_str(trimmed);
            s
        }
    };

    if neg && body != "0" {
        format!("-{body}")
    } else {
        body
    }
}

pub fn chinese_int_to_utf8(n: i64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    const SIMP_SMALL: [&str; 4] = ["", "十", "百", "千"];
    const TRAD_SMALL: [&str; 4] = ["", "拾", "佰", "仟"];
    const BIG_UNIT: [&str; 4] = ["", "万", "亿", "兆"];

    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };
    let small = if simplified { &SIMP_SMALL } else { &TRAD_SMALL };

    if n == 0 {
        return dig[0].to_string();
    }

    let mut groups = [0i32; 4];
    let mut gcnt = 0usize;
    let mut tmp = n;
    while tmp > 0 && gcnt < 4 {
        groups[gcnt] = (tmp % 10_000) as i32;
        tmp /= 10_000;
        gcnt += 1;
    }

    let mut out = String::new();
    let mut need_zero = false;
    for g in (0..gcnt).rev() {
        let gv = groups[g];
        if gv == 0 {
            need_zero = true;
            continue;
        }
        if need_zero || (g + 1 < gcnt && gv < 1000) {
            if !out.is_empty() {
                out.push_str(dig[0]);
            }
            need_zero = false;
        }
        let d = [(gv / 1000) % 10, (gv / 100) % 10, (gv / 10) % 10, gv % 10];
        let mut zero_pending = false;
        for (i, &v) in d.iter().enumerate() {
            if v == 0 {
                if !out.is_empty() {
                    zero_pending = true;
                }
            } else {
                if zero_pending {
                    out.push_str(dig[0]);
                    zero_pending = false;
                }
                if !(simplified && g + 1 == gcnt && (10..20).contains(&gv) && i == 2 && v == 1) {
                    out.push_str(dig[v as usize]);
                }
                out.push_str(small[3 - i]);
            }
        }
        out.push_str(BIG_UNIT[g]);
    }
    out
}

pub fn num_to_chinese_text(mut val: f64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };

    let neg = val < 0.0;
    if neg {
        val = -val;
    }
    if !val.is_finite() || val > 9.999_999_999_999e12 {
        return "溢出".to_string();
    }
    if val == 0.0 {
        return dig[0].to_string();
    }

    let ip = val.trunc();
    let mut frac = (val - ip) * 100.0;
    let frac_ip = (frac + 1e-12).trunc();
    if (frac + 1e-12) - frac_ip >= 0.5 {
        frac += 1.0;
    }

    let mut n_int = ip as i64;
    let mut n_frac = frac as i32;
    if n_frac >= 100 {
        n_int += 1;
        n_frac -= 100;
    }

    let mut out = String::new();
    if neg {
        out.push('负');
    }
    out.push_str(&chinese_int_to_utf8(n_int, simplified));
    if n_frac != 0 {
        out.push('点');
        let d1 = (n_frac / 10) as usize;
        let d2 = (n_frac % 10) as usize;
        out.push_str(dig[d1]);
        if d2 != 0 {
            out.push_str(dig[d2]);
        }
    }
    out
}

pub fn num_to_rmb_text(mut val: f64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };

    let neg = val < 0.0;
    if neg {
        val = -val;
    }
    if !val.is_finite() {
        return "溢出".to_string();
    }

    let scaled = val * 100.0 + 1e-12;
    let mut ip = scaled.trunc();
    if scaled - ip >= 0.5 {
        ip += 1.0;
    }
    if ip > 9.999_999_999_999_99e14 {
        return "溢出".to_string();
    }

    let total_fen = ip as i64;
    if total_fen == 0 {
        return format!("{}元整", dig[0]);
    }

    let yuan = total_fen / 100;
    let jiao = ((total_fen / 10) % 10) as usize;
    let fen = (total_fen % 10) as usize;

    let mut out = String::new();
    if neg {
        out.push('负');
    }
    if yuan > 0 {
        out.push_str(&chinese_int_to_utf8(yuan, simplified));
        out.push('元');
    }
    if jiao == 0 && fen == 0 {
        out.push('整');
    } else if jiao == 0 && fen > 0 {
        if yuan > 0 {
            out.push_str(dig[0]);
        }
        out.push_str(dig[fen]);
        out.push('分');
    } else if jiao > 0 && fen == 0 {
        out.push_str(dig[jiao]);
        out.push_str("角整");
    } else {
        out.push_str(dig[jiao]);
        out.push('角');
        out.push_str(dig[fen]);
        out.push('分');
    }
    out
}

// 8. Thread-Safe Deterministic MT19937 PRNG (`置随机数种子` / `取随机数`)

struct Mt19937 {
    mt: [u32; 624],
    index: usize,
    inc: u32,
}

impl Mt19937 {
    fn new(seed: u32) -> Self {
        let mut s = Self {
            mt: [0u32; 624],
            index: 624,
            inc: 0,
        };
        s.reseed(seed);
        s
    }

    fn reseed(&mut self, seed: u32) {
        self.mt[0] = seed;
        for i in 1..624 {
            let prev = self.mt[i - 1];
            self.mt[i] = 1812433253u32
                .wrapping_mul(prev ^ (prev >> 30))
                .wrapping_add(i as u32);
        }
        self.index = 624;
    }

    fn twist(&mut self) {
        const MATRIX_A: u32 = 0x9908_B0DF;
        const UPPER_MASK: u32 = 0x8000_0000;
        const LOWER_MASK: u32 = 0x7FFF_FFFF;
        for i in 0..624 {
            let y = (self.mt[i] & UPPER_MASK) | (self.mt[(i + 1) % 624] & LOWER_MASK);
            let mut x = self.mt[(i + 397) % 624] ^ (y >> 1);
            if (y & 1) != 0 {
                x ^= MATRIX_A;
            }
            self.mt[i] = x;
        }
        self.index = 0;
    }

    fn next_u32(&mut self) -> u32 {
        if self.index >= 624 {
            self.twist();
        }
        let mut y = self.mt[self.index];
        self.index += 1;
        y ^= y >> 11;
        y ^= (y << 7) & 0x9D2C_5680;
        y ^= (y << 15) & 0xEFC6_0000;
        y ^= y >> 18;
        y
    }
}

fn rng_instance() -> &'static Mutex<Mt19937> {
    static RNG: OnceLock<Mutex<Mt19937>> = OnceLock::new();
    RNG.get_or_init(|| Mutex::new(Mt19937::new(0x5489)))
}

pub fn seed_random(seed: Option<i32>) {
    let mut g = rng_instance().lock().unwrap_or_else(|e| e.into_inner());
    match seed {
        Some(s) => g.reseed(s as u32),
        None => {
            let ticks = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .map(|d| d.as_nanos() as u32)
                .unwrap_or(0x1234_5678);
            let v = ticks.wrapping_add(g.inc);
            g.inc = g.inc.wrapping_add((v & 0xFF).wrapping_add(100));
            g.reseed(v);
        }
    }
}

pub fn next_random_range(mut lo: i32, mut hi: i32) -> i32 {
    if lo < 0 {
        lo = 0;
    }
    if hi < 0 {
        hi = 0;
    }
    if lo > hi {
        core::mem::swap(&mut lo, &mut hi);
    }
    if lo == hi {
        return lo;
    }
    let span = (hi as u64) - (lo as u64) + 1;
    let mut g = rng_instance().lock().unwrap_or_else(|e| e.into_inner());
    let limit = (u32::MAX as u64) - ((u32::MAX as u64) % span);
    loop {
        let r = g.next_u32() as u64;
        if r < limit {
            return lo + (r % span) as i32;
        }
    }
}

// 9. UTF-16 Helper, Debug Formatting, Comparison, Variable & Array Operations

/// Encodes a UTF-8 string into a NUL-terminated UTF-16 `Vec<u16>` for Win32 `*W` APIs.
pub fn utf8_to_wide_null(s: &str) -> Vec<u16> {
    let mut out: Vec<u16> = s.encode_utf16().collect();
    out.push(0);
    out
}

/// Formats an `MDataInf` slot into a UTF-8 display string for debug output (`输出调试文本`).
pub fn format_mdata_debug(arg: &MDataInf) -> String {
    let slot = copy_slot(arg);
    if slot.dt_data_type == SDT_NULL {
        return String::new();
    }
    let val = slot.value;
    if is_array_dt(slot.dt_data_type) {
        let count = unsafe {
            parse_array_header(val.ary_data)
                .map(|h| h.total_elems)
                .unwrap_or(0)
        };
        return format!("数组:{count}");
    }
    unsafe {
        match slot.dt_data_type {
            SDT_TEXT => read_text_lossy(&slot),
            SDT_BIN => format!("字节集:{}", read_bytes(&slot).len()),
            SDT_BOOL => {
                if val.bool_val != 0 {
                    "真".to_string()
                } else {
                    "假".to_string()
                }
            }
            SDT_DATE_TIME => datetime::format_datetime_utf8(val.date_val, 0),
            SDT_BYTE => val.byte_val.to_string(),
            SDT_SHORT => val.short_val.to_string(),
            SDT_UINT16 => val.uint16_val.to_string(),
            SDT_INT => val.int_val.to_string(),
            SDT_UINT32 => val.uint_val.to_string(),
            SDT_INT64 => val.int64_val.to_string(),
            SDT_UINT64 => val.uint64_val.to_string(),
            SDT_INT_PTR => val.intptr_val.to_string(),
            SDT_PTR => val.uintptr_val.to_string(),
            SDT_SUB_PTR => val.sub_code_adr.to_string(),
            SDT_FLOAT => float_to_text(val.float_val),
            SDT_DOUBLE => double_to_text(val.double_val),
            JSON_DATA_TYPE | 52 => crate::runtime::json::format_compound_json(val.compound_data),
            _ => String::new(),
        }
    }
}

/// Compares two `MDataInf` values across text, bytes, bool, date, integer, and float types.
pub fn compare_mdata(a: &MDataInf, b: &MDataInf) -> Option<core::cmp::Ordering> {
    let sa = copy_slot(a);
    let sb = copy_slot(b);
    let va = sa.value;
    let vb = sb.value;
    unsafe {
        match (sa.dt_data_type, sb.dt_data_type) {
            (SDT_TEXT, SDT_TEXT) => Some(read_text_lossy(&sa).cmp(&read_text_lossy(&sb))),
            (SDT_BIN, SDT_BIN) => Some(read_bytes(&sa).cmp(read_bytes(&sb))),
            (SDT_BOOL, SDT_BOOL) => Some(read_bool(&sa).cmp(&read_bool(&sb))),
            (SDT_DATE_TIME, _) | (_, SDT_DATE_TIME) => read_date(&sa).partial_cmp(&read_date(&sb)),
            (SDT_INT64, SDT_INT64) => Some(va.int64_val.cmp(&vb.int64_val)),
            (SDT_UINT64, SDT_UINT64) => Some(va.uint64_val.cmp(&vb.uint64_val)),
            (SDT_PTR, SDT_PTR) => Some(va.uintptr_val.cmp(&vb.uintptr_val)),
            (SDT_INT_PTR, SDT_INT_PTR) => Some(va.intptr_val.cmp(&vb.intptr_val)),
            (SDT_SUB_PTR, SDT_SUB_PTR) => Some(va.sub_code_adr.cmp(&vb.sub_code_adr)),
            _ => read_numeric_f64(&sa).partial_cmp(&read_numeric_f64(&sb)),
        }
    }
}

/// Writes a single `MDataInf` value into an array element buffer slot of type `elem_dt`.
pub unsafe fn write_mdata_to_elem(dst_elem: *mut u8, src: &MDataInf, elem_dt: DataType) {
    let slot = copy_slot(src);
    match base_data_type(elem_dt) {
        SDT_BYTE => ptr::write_unaligned(dst_elem, read_i64(&slot) as u8),
        SDT_SHORT => ptr::write_unaligned(dst_elem as *mut i16, read_i64(&slot) as i16),
        SDT_UINT16 => ptr::write_unaligned(dst_elem as *mut u16, read_i64(&slot) as u16),
        SDT_INT => ptr::write_unaligned(dst_elem as *mut i32, read_i32(&slot)),
        SDT_UINT32 => ptr::write_unaligned(dst_elem as *mut u32, read_i64(&slot) as u32),
        SDT_INT64 => ptr::write_unaligned(dst_elem as *mut i64, read_i64(&slot)),
        SDT_UINT64 => ptr::write_unaligned(dst_elem as *mut u64, read_i64(&slot) as u64),
        SDT_INT_PTR => ptr::write_unaligned(dst_elem as *mut isize, read_i64(&slot) as isize),
        SDT_PTR => ptr::write_unaligned(dst_elem as *mut usize, read_i64(&slot) as usize),
        SDT_FLOAT => ptr::write_unaligned(dst_elem as *mut f32, read_numeric_f64(&slot) as f32),
        SDT_DOUBLE => ptr::write_unaligned(dst_elem as *mut f64, read_numeric_f64(&slot)),
        SDT_BOOL => {
            let v: i32 = if read_bool(&slot) { 1 } else { 0 };
            ptr::write_unaligned(dst_elem as *mut i32, v);
        }
        SDT_DATE_TIME => ptr::write_unaligned(dst_elem as *mut f64, read_date(&slot)),
        SDT_SUB_PTR => ptr::write_unaligned(dst_elem as *mut usize, read_i64(&slot) as usize),
        SDT_TEXT => {
            let s = if slot.dt_data_type == SDT_TEXT {
                read_text_lossy(&slot)
            } else {
                format_mdata_debug(&slot)
            };
            let p = edk::host::clone_text(&s);
            ptr::write_unaligned(dst_elem as *mut *mut c_char, p);
        }
        SDT_BIN => {
            let p = if slot.dt_data_type == SDT_BIN {
                edk::host::clone_bin(read_bytes(&slot))
            } else {
                edk::host::clone_bin(&[])
            };
            ptr::write_unaligned(dst_elem as *mut *mut Byte, p);
        }
        _ => {}
    }
}

/// Assigns `src` into a ByRef variable or array variable slot `dst` (`赋值` / `连续赋值`).
pub fn assign_var_slot(dst: &MDataInf, src: &MDataInf) {
    let dslot = copy_slot(dst);
    if is_array_dt(dslot.dt_data_type) {
        array_copy(dst, src);
        return;
    }
    let sslot = copy_slot(src);
    unsafe {
        match base_data_type(dslot.dt_data_type) {
            SDT_BYTE => write_byref_byte(&dslot, read_i64(&sslot) as u8),
            SDT_SHORT => write_byref_short(&dslot, read_i64(&sslot) as i16),
            SDT_UINT16 => {
                if !dslot.value.p_uint16.is_null() {
                    *dslot.value.p_uint16 = read_i64(&sslot) as u16;
                }
            }
            SDT_INT => write_byref_int(&dslot, read_i32(&sslot)),
            SDT_UINT32 => {
                if !dslot.value.p_uint.is_null() {
                    *dslot.value.p_uint = read_i64(&sslot) as u32;
                }
            }
            SDT_INT64 => write_byref_int64(&dslot, read_i64(&sslot)),
            SDT_UINT64 => {
                if !dslot.value.p_uint64.is_null() {
                    *dslot.value.p_uint64 = read_i64(&sslot) as u64;
                }
            }
            SDT_INT_PTR => {
                if !dslot.value.p_intptr.is_null() {
                    *dslot.value.p_intptr = read_i64(&sslot) as isize;
                }
            }
            SDT_PTR => {
                if !dslot.value.p_uintptr.is_null() {
                    *dslot.value.p_uintptr = read_i64(&sslot) as usize;
                }
            }
            SDT_FLOAT => write_byref_float(&dslot, read_numeric_f64(&sslot) as f32),
            SDT_DOUBLE => write_byref_double(&dslot, read_numeric_f64(&sslot)),
            SDT_BOOL => write_byref_bool(&dslot, read_bool(&sslot)),
            SDT_DATE_TIME => write_byref_date(&dslot, read_date(&sslot)),
            SDT_SUB_PTR => {
                if !dslot.value.p_sub_code_adr.is_null() {
                    *dslot.value.p_sub_code_adr = read_i64(&sslot) as usize;
                }
            }
            SDT_TEXT => write_byref_text(&dslot, &read_text_lossy(&sslot)),
            SDT_BIN => write_byref_bytes(&dslot, read_bytes(&sslot)),
            _ => {}
        }
    }
}

/// `重定义数组` (`ReDim`) implementation.
pub fn array_redim(ary_var: &MDataInf, keep_old: bool, new_dims: &[i32]) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL || new_dims.is_empty() {
        return;
    }
    for &d in new_dims {
        if d < 0 {
            edk::host::report_error("重定义数组的维上限值不能小于零");
            return;
        }
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    let (new_ptr, new_data) = alloc_array_raw(new_dims, elem_size);
    if new_ptr.is_null() {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        if keep_old {
            if let (Some(old_hdr), Some(new_hdr)) =
                (parse_array_header(old_ptr), parse_array_header(new_ptr))
            {
                let copy_n = old_hdr.total_elems.min(new_hdr.total_elems);
                for i in 0..copy_n {
                    clone_array_element(
                        new_data.add(i * elem_size),
                        old_hdr.data_ptr.add(i * elem_size),
                        elem_dt,
                        elem_size,
                    );
                }
            }
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, new_ptr);
    }
}

/// `复制数组` (`CopyAry`) implementation.
pub fn array_copy(dst_var: &MDataInf, src_ary_data: &MDataInf) {
    let dslot = copy_slot(dst_var);
    let sslot = copy_slot(src_ary_data);
    if base_data_type(dslot.dt_data_type) == SDT_NULL
        || base_data_type(sslot.dt_data_type) == SDT_NULL
    {
        return;
    }
    let elem_dt = base_data_type(dslot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    let src_ptr = read_array_data_ptr(&sslot);
    unsafe {
        let old_ptr = read_var_array_ptr(&dslot);
        if old_ptr == src_ptr && !old_ptr.is_null() {
            return;
        }
        let Some(src_hdr) = parse_array_header(src_ptr) else {
            let (empty_ptr, _) = alloc_array_raw(&[0], elem_size);
            if !old_ptr.is_null() {
                free_array_and_elements(old_ptr, elem_dt);
            }
            write_var_array_ptr(&dslot, empty_ptr);
            return;
        };
        let (new_ptr, new_data) = alloc_array_raw(&src_hdr.dims, elem_size);
        if new_ptr.is_null() {
            return;
        }
        for i in 0..src_hdr.total_elems {
            clone_array_element(
                new_data.add(i * elem_size),
                src_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&dslot, new_ptr);
    }
}

/// `加入成员` (`AddElement`) implementation.
pub fn array_add_element(ary_var: &MDataInf, elem_arg: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let old_total = unsafe {
        parse_array_header(read_var_array_ptr(&slot))
            .map(|h| h.total_elems)
            .unwrap_or(0)
    };
    array_ins_element(ary_var, (old_total as i32).saturating_add(1), elem_arg);
}

/// `插入成员` (`InsElement`) implementation (1-based `pos_1based`).
pub fn array_ins_element(ary_var: &MDataInf, pos_1based: i32, elem_arg: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        let old_hdr = parse_array_header(old_ptr);
        let old_total = old_hdr.as_ref().map(|h| h.total_elems).unwrap_or(0);
        if pos_1based < 1 || (pos_1based as usize) > old_total + 1 {
            return;
        }
        let insert_idx = (pos_1based - 1) as usize;

        let eslot = copy_slot(elem_arg);
        let (add_count, src_ary_hdr) = if is_array_dt(eslot.dt_data_type) {
            match parse_array_header(read_array_data_ptr(&eslot)) {
                Some(h) => (h.total_elems, Some(h)),
                None => (0, None),
            }
        } else {
            (1, None)
        };
        if add_count == 0 {
            return;
        }
        let Some(new_total) = old_total.checked_add(add_count) else {
            return;
        };
        if new_total > i32::MAX as usize {
            return;
        }
        // Fast path: 1D array receiving a single element — stage the new element first
        // (preserving aliasing safety for self-insertion like `加入成员(a, a[1])`),
        // then grow the array buffer in-place via `edk::host::realloc` without deep-cloning
        // every existing element.
        if src_ary_hdr.is_none()
            && elem_size <= 16
            && old_hdr.as_ref().is_some_and(|h| h.dims.len() == 1)
        {
            if let Some(new_bytes) = new_total
                .checked_mul(elem_size)
                .and_then(|b| b.checked_add(8))
            {
                let mut staged = [0u8; 16];
                write_mdata_to_elem(staged.as_mut_ptr(), &eslot, elem_dt);
                let new_ptr = edk::host::realloc(old_ptr, new_bytes);
                if new_ptr.is_null() {
                    let base = base_data_type(elem_dt);
                    if base == SDT_TEXT || base == SDT_BIN {
                        let p = ptr::read_unaligned(staged.as_ptr() as *const *mut c_void);
                        if !p.is_null() {
                            edk::host::free(p);
                        }
                    }
                    return;
                }
                ptr::write_unaligned((new_ptr as *mut i32).add(1), new_total as i32);
                let new_data = (new_ptr as *mut u8).add(8);
                if insert_idx < old_total {
                    ptr::copy(
                        new_data.add(insert_idx * elem_size),
                        new_data.add((insert_idx + 1) * elem_size),
                        (old_total - insert_idx) * elem_size,
                    );
                }
                ptr::copy_nonoverlapping(
                    staged.as_ptr(),
                    new_data.add(insert_idx * elem_size),
                    elem_size,
                );
                write_var_array_ptr(&slot, new_ptr);
                return;
            }
        }
        let (new_ptr, new_data) = alloc_array_raw(&[new_total as i32], elem_size);
        if new_ptr.is_null() {
            return;
        }
        if let Some(ref oh) = old_hdr {
            for i in 0..insert_idx {
                clone_array_element(
                    new_data.add(i * elem_size),
                    oh.data_ptr.add(i * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        }
        if let Some(ref sh) = src_ary_hdr {
            for j in 0..sh.total_elems {
                clone_array_element(
                    new_data.add((insert_idx + j) * elem_size),
                    sh.data_ptr.add(j * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        } else {
            write_mdata_to_elem(new_data.add(insert_idx * elem_size), &eslot, elem_dt);
        }
        if let Some(ref oh) = old_hdr {
            for i in insert_idx..old_total {
                clone_array_element(
                    new_data.add((i + add_count) * elem_size),
                    oh.data_ptr.add(i * elem_size),
                    elem_dt,
                    elem_size,
                );
            }
        }
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, new_ptr);
    }
}

/// `删除成员` (`RemoveElement`) implementation (1-based `pos_1based`).
pub fn array_remove_element(ary_var: &MDataInf, pos_1based: i32, count: i32) -> i32 {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL || pos_1based < 1 || count <= 0 {
        return 0;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return 0;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        let Some(old_hdr) = parse_array_header(old_ptr) else {
            return 0;
        };
        let start = (pos_1based - 1) as usize;
        if start >= old_hdr.total_elems {
            return 0;
        }
        let del = (count as usize).min(old_hdr.total_elems - start);
        let new_total = old_hdr.total_elems - del;
        let (new_ptr, new_data) = alloc_array_raw(&[new_total as i32], elem_size);
        if new_ptr.is_null() {
            return 0;
        }
        for i in 0..start {
            clone_array_element(
                new_data.add(i * elem_size),
                old_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        for i in (start + del)..old_hdr.total_elems {
            clone_array_element(
                new_data.add((i - del) * elem_size),
                old_hdr.data_ptr.add(i * elem_size),
                elem_dt,
                elem_size,
            );
        }
        free_array_and_elements(old_ptr, elem_dt);
        write_var_array_ptr(&slot, new_ptr);
        del as i32
    }
}

/// `清除数组` (`RemoveAll`) implementation.
pub fn array_remove_all(ary_var: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt).max(1);
    let (empty_ptr, _) = alloc_array_raw(&[0], elem_size);
    if empty_ptr.is_null() {
        return;
    }
    unsafe {
        let old_ptr = read_var_array_ptr(&slot);
        if !old_ptr.is_null() {
            free_array_and_elements(old_ptr, elem_dt);
        }
        write_var_array_ptr(&slot, empty_ptr);
    }
}

/// `数组排序` (`SortAry`) in-place implementation preserving array dimensions.
pub fn array_sort(ary_var: &MDataInf, asc: bool) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    unsafe {
        let ary_ptr = read_var_array_ptr(&slot);
        let Some(hdr) = parse_array_header(ary_ptr) else {
            return;
        };
        if hdr.total_elems <= 1 {
            return;
        }
        let n = hdr.total_elems;
        macro_rules! sort_ord {
            ($ty:ty) => {{
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut $ty, n);
                if asc {
                    slice.sort_unstable();
                } else {
                    slice.sort_unstable_by(|a, b| b.cmp(a));
                }
            }};
        }
        match elem_dt {
            SDT_BYTE => sort_ord!(u8),
            SDT_SHORT => sort_ord!(i16),
            SDT_UINT16 => sort_ord!(u16),
            SDT_INT | SDT_BOOL => sort_ord!(i32),
            SDT_UINT32 => sort_ord!(u32),
            SDT_INT64 => sort_ord!(i64),
            SDT_UINT64 => sort_ord!(u64),
            SDT_INT_PTR => sort_ord!(isize),
            SDT_PTR | SDT_SUB_PTR => sort_ord!(usize),
            SDT_FLOAT => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut f32, n);
                if asc {
                    slice.sort_unstable_by(|a, b| a.total_cmp(b));
                } else {
                    slice.sort_unstable_by(|a, b| b.total_cmp(a));
                }
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut f64, n);
                if asc {
                    slice.sort_unstable_by(|a, b| a.total_cmp(b));
                } else {
                    slice.sort_unstable_by(|a, b| b.total_cmp(a));
                }
            }
            SDT_TEXT => {
                let slice = core::slice::from_raw_parts_mut(hdr.data_ptr as *mut *mut c_char, n);
                slice.sort_by(|&a, &b| {
                    let sa = if a.is_null() {
                        &[][..]
                    } else {
                        CStr::from_ptr(a).to_bytes()
                    };
                    let sb = if b.is_null() {
                        &[][..]
                    } else {
                        CStr::from_ptr(b).to_bytes()
                    };
                    if asc { sa.cmp(sb) } else { sb.cmp(sa) }
                });
            }
            _ => {}
        }
    }
}

/// `数组清零` (`ZeroAry`) in-place implementation preserving array dimensions.
pub fn array_zero(ary_var: &MDataInf) {
    let slot = copy_slot(ary_var);
    if base_data_type(slot.dt_data_type) == SDT_NULL {
        return;
    }
    let elem_dt = base_data_type(slot.dt_data_type);
    let elem_size = sys_data_type_size(elem_dt);
    if elem_size == 0 {
        return;
    }
    unsafe {
        let ary_ptr = read_var_array_ptr(&slot);
        let Some(hdr) = parse_array_header(ary_ptr) else {
            return;
        };
        if hdr.total_elems == 0 {
            return;
        }
        if elem_dt == SDT_TEXT || elem_dt == SDT_BIN {
            let ptrs = hdr.data_ptr as *mut *mut c_void;
            for i in 0..hdr.total_elems {
                let p = ptr::read_unaligned(ptrs.add(i));
                if !p.is_null() {
                    edk::host::free(p);
                    ptr::write_unaligned(ptrs.add(i), ptr::null_mut());
                }
            }
        } else {
            ptr::write_bytes(hdr.data_ptr, 0, hdr.total_elems * elem_size);
        }
    }
}

/// `数值到格式文本` (`NumToText`) implementation matching `krnln_next`.
pub fn format_num_to_text(mut val: f64, dec_opt: Option<i32>, use_comma: bool) -> String {
    if !val.is_finite() {
        return double_to_text(val);
    }
    let s = if let Some(dec) = dec_opt {
        val = round_double(val, dec);
        if val == 0.0 {
            val = 0.0;
        }
        if dec > 0 {
            let prec = (dec as usize).min(20);
            format!("{val:.prec$}")
        } else {
            format!("{val:.0}")
        }
    } else {
        double_to_text(val)
    };

    if !use_comma || s.contains('e') || s.contains('E') {
        return s;
    }
    let bytes = s.as_bytes();
    let sign_len = if !bytes.is_empty() && (bytes[0] == b'-' || bytes[0] == b'+') {
        1usize
    } else {
        0usize
    };
    let dot_pos = s.find('.');
    let int_end = dot_pos.unwrap_or(s.len());
    let int_len = int_end.saturating_sub(sign_len);
    if int_len <= 3 {
        return s;
    }
    let mut out = String::with_capacity(s.len() + int_len / 3);
    if sign_len > 0 {
        out.push(bytes[0] as char);
    }
    for i in 0..int_len {
        if i > 0 && (int_len - i) % 3 == 0 {
            out.push(',');
        }
        out.push(bytes[sign_len + i] as char);
    }
    if let Some(dp) = dot_pos {
        out.push_str(&s[dp..]);
    }
    out
}

/// Parses a hexadecimal literal string (supporting optional `0x`/`0X`/`&H`/`&h`,
/// fullwidth digits, and leading sign) into a 32-bit signed integer.
pub fn parse_hex_i32(s: &str) -> i32 {
    let norm = to_halfwidth(s);
    let mut t = norm.trim();
    let mut neg = false;
    if let Some(rest) = t.strip_prefix('-') {
        neg = true;
        t = rest.trim_start();
    } else if let Some(rest) = t.strip_prefix('+') {
        t = rest.trim_start();
    }
    if let Some(rest) = t
        .strip_prefix("0x")
        .or_else(|| t.strip_prefix("0X"))
        .or_else(|| t.strip_prefix("&H"))
        .or_else(|| t.strip_prefix("&h"))
    {
        t = rest;
    }
    let mut acc: u64 = 0;
    for b in t.bytes() {
        let d = match b {
            b'0'..=b'9' => (b - b'0') as u64,
            b'a'..=b'f' => (b - b'a' + 10) as u64,
            b'A'..=b'F' => (b - b'A' + 10) as u64,
            b'_' | b' ' => continue,
            _ => break,
        };
        acc = (acc << 4) | d;
    }
    if neg {
        (acc as u32).wrapping_neg() as i32
    } else {
        acc as u32 as i32
    }
}

/// Parses a binary literal string (supporting optional `0b`/`0B`, fullwidth digits,
/// spaces/underscores, and leading sign) into a 32-bit signed integer.
pub fn parse_binary_i32(s: &str) -> i32 {
    let norm = to_halfwidth(s);
    let mut t = norm.trim();
    let mut neg = false;
    if let Some(rest) = t.strip_prefix('-') {
        neg = true;
        t = rest.trim_start();
    } else if let Some(rest) = t.strip_prefix('+') {
        t = rest.trim_start();
    }
    if let Some(rest) = t.strip_prefix("0b").or_else(|| t.strip_prefix("0B")) {
        t = rest;
    }
    let mut acc: u64 = 0;
    for b in t.bytes() {
        match b {
            b'0' => acc <<= 1,
            b'1' => acc = (acc << 1) | 1,
            b'_' | b' ' => continue,
            _ => break,
        }
    }
    if neg {
        (acc as u32).wrapping_neg() as i32
    } else {
        acc as u32 as i32
    }
}

#[cfg(all(test, not(feature = "win32-provider")))]
mod group1_tests {
    use super::*;
    use core::sync::atomic::{AtomicI32, Ordering};
    use edk::abi::{NotifyParam, NotifyRet, NotifySys};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::{Mutex, OnceLock};

    static ERR_COUNT: AtomicI32 = AtomicI32::new(0);

    fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
        static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
        MAP.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "system" fn mock_notify(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc_zeroed(layout);
                if !ptr.is_null() {
                    alloc_map().lock().unwrap().insert(ptr as usize, layout);
                }
                ptr as usize
            }
            NotifySys::NRS_MREALLOC => {
                let new_sz = p2.max(1);
                let new_layout = Layout::from_size_align(new_sz, 8).unwrap();
                let new_ptr = alloc_zeroed(new_layout);
                if new_ptr.is_null() {
                    return 0;
                }
                if p1 != 0 {
                    if let Some(old_layout) = alloc_map().lock().unwrap().remove(&p1) {
                        let copy_n = old_layout.size().min(new_sz);
                        ptr::copy_nonoverlapping(p1 as *const u8, new_ptr, copy_n);
                        dealloc(p1 as *mut u8, old_layout);
                    }
                }
                alloc_map().lock().unwrap().insert(new_ptr as usize, new_layout);
                new_ptr as usize
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    if let Some(layout) = alloc_map().lock().unwrap().remove(&p1) {
                        dealloc(p1 as *mut u8, layout);
                    }
                }
                0
            }
            NotifySys::NRS_RUNTIME_ERR => {
                ERR_COUNT.fetch_add(1, Ordering::SeqCst);
                0
            }
            _ => 0,
        }
    }

    fn call_cmd(slot: usize, args: &mut [MDataInf]) -> MDataInf {
        let info = unsafe { &*crate::edk_lib_info() };
        let fns = unsafe { core::slice::from_raw_parts(info.cmds_func, info.cmd_count as usize) };
        let mut ret = MDataInf::zeroed();
        unsafe {
            fns[slot](&mut ret, args.len() as i32, args.as_mut_ptr());
        }
        ret
    }

    fn mk_i32(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn mk_f64(v: f64) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_DOUBLE;
        m.value.double_val = v;
        m
    }

    fn mk_bool(v: bool) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = if v { 1 } else { 0 };
        m
    }

    fn mk_text(buf: &mut Vec<u8>, s: &str) -> MDataInf {
        buf.clear();
        buf.extend_from_slice(s.as_bytes());
        buf.push(0);
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = buf.as_mut_ptr() as *mut c_char;
        m
    }

    #[test]
    fn group1_math_logic_bitwise_convert_array_and_other() {
        let _host_lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify));

        // 1. Math & Bitwise
        let r = call_cmd(17, &mut [mk_f64(100.0), mk_f64(3.0), mk_f64(4.0)]);
        assert_eq!(unsafe { r.value.double_val }, 8.0);
        let r = call_cmd(18, &mut [mk_f64(100.0), mk_f64(7.0), mk_f64(2.0)]);
        assert_eq!(unsafe { r.value.double_val }, 0.0);
        let r = call_cmd(24, &mut [mk_f64(-2.3)]);
        assert_eq!(unsafe { r.value.int_val }, -3);
        let r = call_cmd(25, &mut [mk_f64(-2.3)]);
        assert_eq!(unsafe { r.value.int_val }, -2);
        for command in [24, 25] {
            let r = call_cmd(command, &mut [mk_f64(-1.0 + f64::EPSILON)]);
            assert_eq!(unsafe { r.value.int_val }, -1);
        }
        let r = call_cmd(26, &mut [mk_f64(123.456), mk_i32(2)]);
        assert!((unsafe { r.value.double_val } - 123.46).abs() < 1e-9);
        let r = call_cmd(48, &mut [mk_i32(0x0F)]);
        assert_eq!(unsafe { r.value.int_val }, !0x0F);
        let r = call_cmd(49, &mut [mk_i32(0xFF), mk_i32(0x3C), mk_i32(0x0F)]);
        assert_eq!(unsafe { r.value.int_val }, 0x0C);
        let r = call_cmd(638, &mut [mk_i32(1), mk_i32(8)]);
        assert_eq!(unsafe { r.value.int_val }, 256);
        let r = call_cmd(640, &mut [mk_i32(0x1234), mk_i32(0x5678)]);
        assert_eq!(unsafe { r.value.int_val }, 0x5678_1234);

        // 2. Add text + Logic compare + TextLikeEqu
        let (mut b1, mut b2) = (Vec::new(), Vec::new());
        for (position, expected) in [(None, 65), (Some(0), 0), (Some(-1), 0), (Some(4), 0)] {
            let p = position.map_or_else(MDataInf::zeroed, mk_i32);
            let r = call_cmd(81, &mut [mk_text(&mut b1, "ABC"), p]);
            assert_eq!(unsafe { r.value.int_val }, expected);
        }
        let r = call_cmd(19, &mut [mk_text(&mut b1, "你好"), mk_text(&mut b2, "世界")]);
        assert_eq!(read_text_lossy(&r), "你好世界");
        edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);

        let r = call_cmd(44, &mut [mk_text(&mut b1, "你好世界"), mk_text(&mut b2, "你好")]);
        assert_eq!(unsafe { r.value.bool_val }, 1);
        let r = call_cmd(38, &mut [mk_text(&mut b1, "中文"), mk_text(&mut b2, "中文")]);
        assert_eq!(unsafe { r.value.bool_val }, 1);
        let r = call_cmd(40, &mut [mk_i32(3), mk_i32(5)]);
        assert_eq!(unsafe { r.value.bool_val }, 1);

        // 3. Multi-D Array lifecycle (ReDim / GetAryElementCount / UBound / Add / Ins / Remove / Sort / Zero / RemoveAll)
        let mut ary_ptr: *mut c_void = ptr::null_mut();
        let mk_ary_var = |p: &mut *mut c_void| {
            let mut m = MDataInf::zeroed();
            m.dt_data_type = SDT_INT | DT_IS_ARY;
            m.value.pp_ary_data = p as *mut *mut c_void;
            m
        };
        call_cmd(55, &mut [mk_ary_var(&mut ary_ptr), mk_bool(false), mk_i32(2), mk_i32(3)]);
        let r = call_cmd(56, &mut [mk_ary_var(&mut ary_ptr)]);
        assert_eq!(unsafe { r.value.int_val }, 6);
        let r = call_cmd(57, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2)]);
        assert_eq!(unsafe { r.value.int_val }, 3);

        // RemoveAll -> Add -> Ins -> Sort -> Remove -> Zero
        call_cmd(62, &mut [mk_ary_var(&mut ary_ptr)]);
        assert_eq!(unsafe { call_cmd(56, &mut [mk_ary_var(&mut ary_ptr)]).value.int_val }, 0);
        call_cmd(59, &mut [mk_ary_var(&mut ary_ptr), mk_i32(30)]);
        call_cmd(59, &mut [mk_ary_var(&mut ary_ptr), mk_i32(10)]);
        call_cmd(60, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2), mk_i32(20)]);
        call_cmd(63, &mut [mk_ary_var(&mut ary_ptr), mk_bool(true)]);
        unsafe {
            let hdr = parse_array_header(ary_ptr).unwrap();
            assert_eq!(hdr.total_elems, 3);
            let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 3);
            assert_eq!(s, &[10, 20, 30]);
        }
        let r = call_cmd(61, &mut [mk_ary_var(&mut ary_ptr), mk_i32(2), mk_i32(1)]);
        assert_eq!(unsafe { r.value.int_val }, 1);
        call_cmd(561, &mut [mk_ary_var(&mut ary_ptr)]);
        unsafe {
            let hdr = parse_array_header(ary_ptr).unwrap();
            let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 2);
            assert_eq!(s, &[0, 0]);
            free_array_and_elements(ary_ptr, SDT_INT);
        }

        // 3b. Real Easy Language ABI: AS_RECEIVE_VAR_ARRAY / AS_RECEIVE_ARRAY_DATA pass pure element type WITHOUT DT_IS_ARY!
        let mut raw_ary_ptr: *mut c_void = ptr::null_mut();
        let mk_raw_ary_var = |p: &mut *mut c_void| {
            let mut m = MDataInf::zeroed();
            m.dt_data_type = SDT_INT; // NO DT_IS_ARY bit!
            m.value.pp_ary_data = p as *mut *mut c_void;
            m
        };
        call_cmd(55, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_bool(false), mk_i32(0)]);
        call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(42)]);
        call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(7)]);
        call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(19)]);
        call_cmd(59, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_i32(3)]);
        call_cmd(63, &mut [mk_raw_ary_var(&mut raw_ary_ptr), mk_bool(true)]);
        unsafe {
            let hdr = parse_array_header(raw_ary_ptr).unwrap();
            assert_eq!(hdr.total_elems, 4);
            let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
            assert_eq!(s, &[3, 7, 19, 42]);
        }
        let mut copy_dst_ptr: *mut c_void = ptr::null_mut();
        let mut src_ary_data = MDataInf::zeroed();
        src_ary_data.dt_data_type = SDT_INT; // NO DT_IS_ARY bit!
        src_ary_data.value.ary_data = raw_ary_ptr;
        call_cmd(58, &mut [mk_raw_ary_var(&mut copy_dst_ptr), src_ary_data]);
        unsafe {
            let hdr = parse_array_header(copy_dst_ptr).unwrap();
            let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
            assert_eq!(s, &[3, 7, 19, 42]);
            free_array_and_elements(copy_dst_ptr, SDT_INT);
        }
        call_cmd(561, &mut [mk_raw_ary_var(&mut raw_ary_ptr)]);
        unsafe {
            let hdr = parse_array_header(raw_ary_ptr).unwrap();
            let s = core::slice::from_raw_parts(hdr.data_ptr as *const i32, 4);
            assert_eq!(s, &[0, 0, 0, 0]);
        }
        call_cmd(62, &mut [mk_raw_ary_var(&mut raw_ary_ptr)]);
        unsafe {
            let hdr = parse_array_header(raw_ary_ptr).unwrap();
            assert_eq!(hdr.total_elems, 0);
            free_array_and_elements(raw_ary_ptr, SDT_INT);
        }

        // 4. Conversions (Val, UNum, NumToRMB, NumToText, Hex, Oct, hex, binary, ReverseIntBytes, PointerToPlatformInt)
        let r = call_cmd(89, &mut [mk_text(&mut b1, "－１２３．４５")]);
        assert!((unsafe { r.value.double_val } - (-123.45)).abs() < 1e-9);
        let r = call_cmd(114, &mut [mk_f64(1205.34), mk_bool(false)]);
        assert_eq!(read_text_lossy(&r), "壹仟贰佰零伍点叁肆");
        edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
        let r = call_cmd(115, &mut [mk_f64(12345.67), mk_bool(false)]);
        assert_eq!(read_text_lossy(&r), "壹万贰仟叁佰肆拾伍元陆角柒分");
        edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
        let r = call_cmd(116, &mut [mk_f64(1234567.895), mk_i32(2), mk_bool(true)]);
        assert_eq!(read_text_lossy(&r), "1,234,567.90");
        edk::host::free(unsafe { r.value.text_ptr } as *mut c_void);
        let r = call_cmd(666, &mut [mk_text(&mut b1, "0x1A2B")]);
        assert_eq!(unsafe { r.value.int_val }, 0x1A2B);
        let r = call_cmd(667, &mut [mk_text(&mut b1, "0b1010_0101")]);
        assert_eq!(unsafe { r.value.int_val }, 0b1010_0101);
        let r = call_cmd(684, &mut [mk_i32(0x1234_5678)]);
        assert_eq!(unsafe { r.value.int_val }, 0x7856_3412);
        let target: usize = 0x1357_2468;
        let mut p_arg = MDataInf::zeroed();
        p_arg.dt_data_type = SDT_PTR;
        p_arg.value.uintptr_val = (&target as *const usize) as usize;
        let r = call_cmd(693, &mut [p_arg]);
        assert_eq!(unsafe { r.value.intptr_val } as usize, target);

        // 5. Debug & Other (assert, iif, choose, RGB, WriteMem, GetKrnlLibVer, GetSysLang, RunConsoleApp)
        let before = ERR_COUNT.load(Ordering::SeqCst);
        call_cmd(199, &mut [mk_bool(false)]);
        assert_eq!(ERR_COUNT.load(Ordering::SeqCst), before + 1);

        let r = call_cmd(201, &mut [mk_bool(false), mk_i32(11), mk_i32(22)]);
        assert_eq!(unsafe { r.value.int_val }, 22);
        let r = call_cmd(202, &mut [mk_i32(2), mk_i32(10), mk_i32(20), mk_i32(30)]);
        assert_eq!(unsafe { r.value.int_val }, 20);
        let r = call_cmd(206, &mut [mk_i32(0x11), mk_i32(0x22), mk_i32(0x33)]);
        assert_eq!(unsafe { r.value.int_val }, 0x0033_2211);
        let r = call_cmd(572, &mut []);
        assert_eq!(unsafe { r.value.int_val }, 1);
        let r = call_cmd(679, &mut []);
        let expected = if cfg!(feature = "ert") { 1.0 } else { 5.7 };
        assert!((unsafe { r.value.double_val } - expected).abs() < 1e-9);

        let mut dst_u32: u32 = 0;
        let mut dst_arg = MDataInf::zeroed();
        dst_arg.dt_data_type = SDT_INT;
        dst_arg.value.uintptr_val = (&mut dst_u32 as *mut u32) as usize;
        call_cmd(581, &mut [mk_i32(0xCAFE_BABEu32 as i32), dst_arg, MDataInf::zeroed()]);
        assert_eq!(dst_u32, 0xCAFE_BABE);

        #[cfg(windows)]
        {
            let mut out_ptr: *mut c_char = ptr::null_mut();
            let mut err_ptr: *mut c_char = ptr::null_mut();
            let mut code: i32 = -1;
            let mut a_out = MDataInf::zeroed();
            a_out.dt_data_type = SDT_TEXT;
            a_out.value.pp_text = &mut out_ptr;
            let mut a_err = MDataInf::zeroed();
            a_err.dt_data_type = SDT_TEXT;
            a_err.value.pp_text = &mut err_ptr;
            let mut a_code = MDataInf::zeroed();
            a_code.dt_data_type = SDT_INT;
            a_code.value.p_int = &mut code;
            let r = call_cmd(
                678,
                &mut [
                    mk_text(&mut b1, "cmd.exe /c echo HELLO_KRNLN_RS"),
                    a_out,
                    a_err,
                    a_code,
                ],
            );
            assert_eq!(unsafe { r.value.bool_val }, 1);
            assert_eq!(code, 0);
            assert!(!out_ptr.is_null());
            let out_s = unsafe { CStr::from_ptr(out_ptr).to_string_lossy().into_owned() };
            assert!(out_s.contains("HELLO_KRNLN_RS"), "got stdout={out_s:?}");
            edk::host::free(out_ptr as *mut c_void);
            edk::host::free(err_ptr as *mut c_void);
        }
        edk::host::set_notify_sys(prev_notify);
    }
}
