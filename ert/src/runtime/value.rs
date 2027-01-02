//! Safe `MDataInf` readers/writers, multi-D Easy Language array helpers,
//! numeric/Chinese formatting, and thread-safe PRNG for `ert`.

mod array;
mod chinese;
mod numeric;
mod random;
#[cfg(all(test, not(feature = "win32-provider")))]
mod tests;

pub use array::*;
pub use chinese::*;
pub use numeric::*;
pub use random::*;

use core::ffi::{c_void, CStr};
use core::ptr;

use edk::abi::{
    DataType, MDataInf, MDataValue, DT_IS_ARY, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL, SDT_BYTE,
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

// 2. Safe MDataInf Readers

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

// 3. Safe MDataInf Return Writers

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

// 4. ByRef Writers (for `AS_RECEIVE_VAR` / `AS_RECEIVE_VAR_ARRAY` slots)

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

// 5. UTF-16 Helper, Debug Formatting, Comparison & Variable Assignment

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
