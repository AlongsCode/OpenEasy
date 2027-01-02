//! Raw ABI implementations for the 6 `edk_raw_cmd!` MySQL commands.

use core::ffi::{c_char, c_void};
use core::ptr;

use edk::abi::*;
use edk::{host, UIntPtr};

use crate::proto::MysqlResult;

use super::datetime::{format_mysql_datetime, parse_mysql_date_field, MIN_OLE_DATE};
use super::ddl::{
    build_change_table_sql, build_table_fields_sql, cstr_to_string, mysql_type_to_custom_type,
    read_field_spec, read_table_alter_spec, FieldInfoAbi, TableAlterAbi, TableAlterSpec,
};
use super::handles::{get_conn, get_result};
use super::operations::query;

#[derive(Clone, Debug)]
enum FieldSelector {
    Index(i32),
    Name(String),
}

unsafe fn read_slot_copy(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx).map(|r| ptr::read_unaligned(r))
}

unsafe fn read_ptr_slot(slot: MDataInf) -> UIntPtr {
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base_dt = slot.dt_data_type & !DT_IS_VAR;
    let addr = match base_dt {
        SDT_PTR => {
            if is_var {
                if slot.value.p_uintptr.is_null() { 0 } else { *slot.value.p_uintptr }
            } else {
                slot.value.uintptr_val
            }
        }
        SDT_INT_PTR => {
            if is_var {
                if slot.value.p_intptr.is_null() { 0 } else { *slot.value.p_intptr as usize }
            } else {
                slot.value.intptr_val as usize
            }
        }
        SDT_INT => {
            if is_var {
                if slot.value.p_int.is_null() { 0 } else { (*slot.value.p_int as u32) as usize }
            } else {
                (slot.value.int_val as u32) as usize
            }
        }
        SDT_UINT32 => {
            if is_var {
                if slot.value.p_uint.is_null() { 0 } else { *slot.value.p_uint as usize }
            } else {
                slot.value.uint_val as usize
            }
        }
        SDT_INT64 => {
            if is_var {
                if slot.value.p_int64.is_null() { 0 } else { *slot.value.p_int64 as usize }
            } else {
                slot.value.int64_val as usize
            }
        }
        SDT_UINT64 => {
            if is_var {
                if slot.value.p_uint64.is_null() { 0 } else { *slot.value.p_uint64 as usize }
            } else {
                slot.value.uint64_val as usize
            }
        }
        _ => slot.value.uintptr_val,
    };
    UIntPtr(addr)
}

unsafe fn read_field_selector(slot: MDataInf) -> Option<FieldSelector> {
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base_dt = slot.dt_data_type & !DT_IS_VAR;
    match base_dt {
        SDT_TEXT => {
            let p = if is_var {
                if slot.value.pp_text.is_null() {
                    ptr::null()
                } else {
                    *slot.value.pp_text as *const c_char
                }
            } else {
                slot.value.text_ptr as *const c_char
            };
            Some(FieldSelector::Name(cstr_to_string(p)))
        }
        SDT_INT => {
            let v = if is_var {
                if slot.value.p_int.is_null() { 0 } else { *slot.value.p_int }
            } else {
                slot.value.int_val
            };
            Some(FieldSelector::Index(v))
        }
        SDT_BYTE => {
            let v = if is_var {
                if slot.value.p_byte.is_null() { 0 } else { *slot.value.p_byte }
            } else {
                slot.value.byte_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_SHORT => {
            let v = if is_var {
                if slot.value.p_short.is_null() { 0 } else { *slot.value.p_short }
            } else {
                slot.value.short_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_INT64 => {
            let v = if is_var {
                if slot.value.p_int64.is_null() { 0 } else { *slot.value.p_int64 }
            } else {
                slot.value.int64_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT16 => {
            let v = if is_var {
                if slot.value.p_uint16.is_null() { 0 } else { *slot.value.p_uint16 }
            } else {
                slot.value.uint16_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT32 => {
            let v = if is_var {
                if slot.value.p_uint.is_null() { 0 } else { *slot.value.p_uint }
            } else {
                slot.value.uint_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT64 => {
            let v = if is_var {
                if slot.value.p_uint64.is_null() { 0 } else { *slot.value.p_uint64 }
            } else {
                slot.value.uint64_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_FLOAT => {
            let v = if is_var {
                if slot.value.p_float.is_null() { 0.0 } else { *slot.value.p_float }
            } else {
                slot.value.float_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_DOUBLE => {
            let v = if is_var {
                if slot.value.p_double.is_null() { 0.0 } else { *slot.value.p_double }
            } else {
                slot.value.double_val
            };
            Some(FieldSelector::Index(v as i64 as i32))
        }
        SDT_INT_PTR => {
            let v = if is_var {
                if slot.value.p_intptr.is_null() { 0 } else { *slot.value.p_intptr }
            } else {
                slot.value.intptr_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_PTR => {
            let v = if is_var {
                if slot.value.p_uintptr.is_null() { 0 } else { *slot.value.p_uintptr }
            } else {
                slot.value.uintptr_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        _ => None,
    }
}

fn resolve_col_index(rs: &MysqlResult, sel: &FieldSelector) -> Option<usize> {
    match sel {
        FieldSelector::Index(i) => {
            if *i >= 0 && (*i as usize) < rs.fields.len() {
                Some(*i as usize)
            } else {
                None
            }
        }
        FieldSelector::Name(name) => rs.find_field(name),
    }
}

fn parse_c_i64(s: &str) -> i64 {
    let trimmed = s.trim_start();
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    if bytes.get(i).is_some_and(|&b| b == b'+' || b == b'-') {
        i += 1;
    }
    let start_digits = i;
    while bytes.get(i).is_some_and(|b| b.is_ascii_digit()) {
        i += 1;
    }
    if i == start_digits {
        return 0;
    }
    trimmed[..i].parse::<i64>().unwrap_or(0)
}

fn parse_c_f64(s: &str) -> f64 {
    let trimmed = s.trim_start();
    if let Ok(v) = trimmed.parse::<f64>() {
        return v;
    }
    // Fallback: take longest valid float prefix (matches C `atof`).
    let bytes = trimmed.as_bytes();
    let mut end = 0usize;
    while end < bytes.len()
        && matches!(
            bytes[end],
            b'0'..=b'9' | b'+' | b'-' | b'.' | b'e' | b'E'
        )
    {
        end += 1;
    }
    while end > 0 {
        if let Ok(v) = trimmed[..end].parse::<f64>() {
            return v;
        }
        end -= 1;
    }
    0.0
}

unsafe fn set_ret_bool(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.bool_val = if v { 1 } else { 0 };
        slot.dt_data_type = SDT_BOOL;
        ptr::write_unaligned(ret, slot);
    }
}

unsafe fn set_ret_int(ret: *mut MDataInf, v: i32) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.int_val = v;
        slot.dt_data_type = SDT_INT;
        ptr::write_unaligned(ret, slot);
    }
}

unsafe fn set_ret_text(ret: *mut MDataInf, s: &str) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.text_ptr = host::clone_text(s);
        slot.dt_data_type = SDT_TEXT;
        ptr::write_unaligned(ret, slot);
    }
}

/// Raw implementation of Cmd 6 `读字段值` (`mysql_elib_mysql_fetch_text`).
pub fn raw_fetch_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
        ) else {
            set_ret_bool(ret, false);
            return;
        };

        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_bool(ret, false);
            return;
        };

        let (col_type, cell_opt) = {
            let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
            let Some(col_idx) = resolve_col_index(&rs, &sel) else {
                set_ret_bool(ret, false);
                return;
            };
            let Some(row) = rs.peek_row() else {
                set_ret_bool(ret, false);
                return;
            };
            let col_type = rs.fields[col_idx].column_type;
            let cell = row.get(col_idx).and_then(|c| c.clone());
            (col_type, cell)
        };

        let out_dt = a2.dt_data_type & !DT_IS_VAR;

        // Free previous text/bin allocation before writing new value.
        if out_dt == SDT_TEXT && !a2.value.pp_text.is_null() {
            host::free(*a2.value.pp_text as *mut c_void);
            *a2.value.pp_text = ptr::null_mut();
        } else if out_dt == SDT_BIN && !a2.value.pp_bin.is_null() {
            host::free(*a2.value.pp_bin as *mut c_void);
            *a2.value.pp_bin = ptr::null_mut();
        }

        match cell_opt {
            None => match out_dt {
                SDT_BYTE => {
                    if !a2.value.p_byte.is_null() {
                        *a2.value.p_byte = 0;
                    }
                }
                SDT_SHORT => {
                    if !a2.value.p_short.is_null() {
                        *a2.value.p_short = 0;
                    }
                }
                SDT_INT => {
                    if !a2.value.p_int.is_null() {
                        *a2.value.p_int = 0;
                    }
                }
                SDT_INT64 => {
                    if !a2.value.p_int64.is_null() {
                        *a2.value.p_int64 = 0;
                    }
                }
                SDT_UINT16 => {
                    if !a2.value.p_uint16.is_null() {
                        *a2.value.p_uint16 = 0;
                    }
                }
                SDT_UINT32 => {
                    if !a2.value.p_uint.is_null() {
                        *a2.value.p_uint = 0;
                    }
                }
                SDT_UINT64 => {
                    if !a2.value.p_uint64.is_null() {
                        *a2.value.p_uint64 = 0;
                    }
                }
                SDT_INT_PTR => {
                    if !a2.value.p_intptr.is_null() {
                        *a2.value.p_intptr = 0;
                    }
                }
                SDT_PTR => {
                    if !a2.value.p_uintptr.is_null() {
                        *a2.value.p_uintptr = 0;
                    }
                }
                SDT_FLOAT => {
                    if !a2.value.p_float.is_null() {
                        *a2.value.p_float = 0.0;
                    }
                }
                SDT_DOUBLE => {
                    if !a2.value.p_double.is_null() {
                        *a2.value.p_double = 0.0;
                    }
                }
                SDT_BOOL => {
                    if !a2.value.p_bool.is_null() {
                        *a2.value.p_bool = 0;
                    }
                }
                SDT_DATE_TIME => {
                    if !a2.value.p_date.is_null() {
                        *a2.value.p_date = MIN_OLE_DATE;
                    }
                }
                SDT_TEXT => {
                    if !a2.value.pp_text.is_null() {
                        *a2.value.pp_text = host::clone_text("");
                    }
                }
                SDT_BIN => {
                    if !a2.value.pp_bin.is_null() {
                        *a2.value.pp_bin = host::clone_bin(&[]);
                    }
                }
                _ => {}
            },
            Some(bytes) => {
                let text = String::from_utf8_lossy(&bytes);
                match out_dt {
                    SDT_BYTE => {
                        if !a2.value.p_byte.is_null() {
                            *a2.value.p_byte = parse_c_i64(&text) as u8;
                        }
                    }
                    SDT_SHORT => {
                        if !a2.value.p_short.is_null() {
                            *a2.value.p_short = parse_c_i64(&text) as i16;
                        }
                    }
                    SDT_INT => {
                        if !a2.value.p_int.is_null() {
                            *a2.value.p_int = parse_c_i64(&text) as i32;
                        }
                    }
                    SDT_INT64 => {
                        if !a2.value.p_int64.is_null() {
                            *a2.value.p_int64 = parse_c_i64(&text);
                        }
                    }
                    SDT_UINT16 => {
                        if !a2.value.p_uint16.is_null() {
                            *a2.value.p_uint16 = parse_c_i64(&text) as u16;
                        }
                    }
                    SDT_UINT32 => {
                        if !a2.value.p_uint.is_null() {
                            *a2.value.p_uint = parse_c_i64(&text) as u32;
                        }
                    }
                    SDT_UINT64 => {
                        if !a2.value.p_uint64.is_null() {
                            *a2.value.p_uint64 = text.trim().parse::<u64>().unwrap_or(0);
                        }
                    }
                    SDT_INT_PTR => {
                        if !a2.value.p_intptr.is_null() {
                            *a2.value.p_intptr = parse_c_i64(&text) as isize;
                        }
                    }
                    SDT_PTR => {
                        if !a2.value.p_uintptr.is_null() {
                            *a2.value.p_uintptr = text.trim().parse::<usize>().unwrap_or(0);
                        }
                    }
                    SDT_FLOAT => {
                        if !a2.value.p_float.is_null() {
                            *a2.value.p_float = parse_c_f64(&text) as f32;
                        }
                    }
                    SDT_DOUBLE => {
                        if !a2.value.p_double.is_null() {
                            *a2.value.p_double = parse_c_f64(&text);
                        }
                    }
                    SDT_BOOL => {
                        if !a2.value.p_bool.is_null() {
                            let truthy = bytes
                                .first()
                                .copied()
                                .is_some_and(|b| b != b'0' && b != 0);
                            *a2.value.p_bool = if truthy { 1 } else { 0 };
                        }
                    }
                    SDT_DATE_TIME => {
                        if !a2.value.p_date.is_null() {
                            if let Some(dt) = parse_mysql_date_field(col_type, &text) {
                                *a2.value.p_date = dt;
                            }
                        }
                    }
                    SDT_TEXT => {
                        if !a2.value.pp_text.is_null() {
                            let nul_pos =
                                bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
                            let raw_slice = &bytes[..nul_pos];
                            let dst = host::alloc(raw_slice.len() + 1) as *mut u8;
                            if !dst.is_null() {
                                if !raw_slice.is_empty() {
                                    ptr::copy_nonoverlapping(
                                        raw_slice.as_ptr(),
                                        dst,
                                        raw_slice.len(),
                                    );
                                }
                                *dst.add(raw_slice.len()) = 0;
                            }
                            *a2.value.pp_text = dst as *mut c_char;
                        }
                    }
                    SDT_BIN => {
                        if !a2.value.pp_bin.is_null() {
                            *a2.value.pp_bin = host::clone_bin(&bytes);
                        }
                    }
                    _ => {}
                }
            }
        }

        set_ret_bool(ret, true);
    }
}

/// Raw implementation of Cmd 22 `取字段属性` (`mysql_elib_mysql_fetch_field_type`).
pub fn raw_fetch_field_type(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1)) = (read_slot_copy(args, 0), read_slot_copy(args, 1)) else {
            set_ret_int(ret, -1);
            return;
        };
        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_int(ret, -1);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_int(ret, -1);
            return;
        };
        let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
        let Some(col_idx) = resolve_col_index(&rs, &sel) else {
            set_ret_int(ret, -1);
            return;
        };
        let custom = mysql_type_to_custom_type(rs.fields[col_idx].column_type);
        set_ret_int(ret, custom);
    }
}

/// Raw implementation of Cmd 47 `字段是否为空` (`mysql_elib_mysql_field_is_null`).
/// Note: matching original semantics, returns `true` if NOT NULL, `false` if NULL or error.
pub fn raw_field_is_null(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1)) = (read_slot_copy(args, 0), read_slot_copy(args, 1)) else {
            set_ret_bool(ret, false);
            return;
        };
        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_bool(ret, false);
            return;
        };
        let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
        let Some(col_idx) = resolve_col_index(&rs, &sel) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(row) = rs.peek_row() else {
            set_ret_bool(ret, false);
            return;
        };
        let not_null = row.get(col_idx).is_some_and(|c| c.is_some());
        set_ret_bool(ret, not_null);
    }
}

/// Raw implementation of Cmd 45 `到MYSQL文本` (`mysql_elib_mysql_type`).
pub fn raw_to_mysql_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let Some(a0) = read_slot_copy(args, 0) else {
            set_ret_text(ret, "");
            return;
        };
        let is_var = (a0.dt_data_type & DT_IS_VAR) != 0;
        let base_dt = a0.dt_data_type & !DT_IS_VAR;
        match base_dt {
            SDT_BOOL => {
                let b = if is_var {
                    !a0.value.p_bool.is_null() && *a0.value.p_bool != 0
                } else {
                    a0.value.bool_val != 0
                };
                set_ret_text(ret, if b { "1" } else { "0" });
            }
            SDT_DATE_TIME => {
                let d = if is_var {
                    if a0.value.p_date.is_null() {
                        return set_ret_text(ret, "");
                    }
                    *a0.value.p_date
                } else {
                    a0.value.date_val
                };
                let kind = match read_slot_copy(args, 1) {
                    Some(a1) if a1.dt_data_type != SDT_NULL => a1.value.int_val,
                    _ => 12,
                };
                let formatted = format_mysql_datetime(d, kind);
                set_ret_text(ret, &formatted);
            }
            _ => set_ret_text(ret, ""),
        }
    }
}

unsafe fn get_compound_ptr<T>(slot: MDataInf) -> *const T {
    if slot.dt_data_type == SDT_NULL {
        return ptr::null();
    }
    if (slot.dt_data_type & DT_IS_VAR) != 0 {
        if slot.value.pp_compound_data.is_null() {
            ptr::null()
        } else {
            (*slot.value.pp_compound_data) as *const T
        }
    } else {
        slot.value.compound_data as *const T
    }
}

/// Raw implementation of Cmd 29 `创建表` (`mysql_elib_mysql_create_table`).
pub fn raw_create_table(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
        ) else {
            set_ret_bool(ret, false);
            return;
        };
        let handle = read_ptr_slot(a0);
        if get_conn(handle).is_none() {
            set_ret_bool(ret, false);
            return;
        }
        let table = cstr_to_string(a1.value.text_ptr);
        let ary_raw = if (a2.dt_data_type & DT_IS_VAR) != 0 {
            if a2.value.pp_ary_data.is_null() {
                ptr::null()
            } else {
                *a2.value.pp_ary_data as *const u8
            }
        } else {
            a2.value.ary_data as *const u8
        };
        if ary_raw.is_null() {
            set_ret_bool(ret, false);
            return;
        }
        let dims = ptr::read_unaligned(ary_raw as *const i32);
        if dims <= 0 || dims > 16 {
            set_ret_bool(ret, false);
            return;
        }
        let mut total: usize = 1;
        for d in 0..(dims as usize) {
            let dim_len = ptr::read_unaligned(ary_raw.add(4 * (1 + d)) as *const i32);
            if dim_len < 0 {
                set_ret_bool(ret, false);
                return;
            }
            total = total.saturating_mul(dim_len as usize);
        }
        let header_bytes = 4 * (1 + dims as usize);
        let ptr_table = ary_raw.add(header_bytes) as *const *const FieldInfoAbi;

        let mut specs = Vec::with_capacity(total);
        for i in 0..total {
            let elem_ptr = ptr::read_unaligned(ptr_table.add(i));
            if let Some(spec) = read_field_spec(elem_ptr) {
                specs.push(spec);
            }
        }

        let Some(fields_sql) = build_table_fields_sql(&specs) else {
            set_ret_bool(ret, false);
            return;
        };
        let sql = format!("create table {table} ({fields_sql})");
        let ok = query(handle, &sql);
        set_ret_bool(ret, ok);
    }
}

/// Raw implementation of Cmd 30 `修改表` (`mysql_elib_mysql_change_table`).
pub fn raw_change_table(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2), Some(a3), Some(a4)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
            read_slot_copy(args, 3),
            read_slot_copy(args, 4),
        ) else {
            set_ret_bool(ret, false);
            return;
        };
        let handle = read_ptr_slot(a0);
        if get_conn(handle).is_none() {
            set_ret_bool(ret, false);
            return;
        }
        let table = cstr_to_string(a1.value.text_ptr);
        let alter_ptr = get_compound_ptr::<TableAlterAbi>(a2);
        let alter = read_table_alter_spec(alter_ptr).unwrap_or(TableAlterSpec {
            field_name: String::new(),
            field_info: String::new(),
            index: String::new(),
            primary: String::new(),
        });
        let alter_type = a4.value.int_val;
        let field = if alter_type == 1 || alter_type == 2 {
            let field_ptr = get_compound_ptr::<FieldInfoAbi>(a3);
            read_field_spec(field_ptr)
        } else {
            None
        };

        let Some(sql) = build_change_table_sql(&table, &alter, field.as_ref(), alter_type) else {
            set_ret_bool(ret, false);
            return;
        };
        let ok = query(handle, &sql);
        set_ret_bool(ret, ok);
    }
}
