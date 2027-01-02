//! Memory read/write/alloc, control-flow selection, trace formatting, and verify helpers.

use core::ffi::c_char;
use core::ptr;

use edk::abi::*;

use super::console_io::emit_debug_line;
use crate::runtime::{datetime, value};

pub(crate) fn iif_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    use crate::runtime::value;
            if args.len() < 3 {
                value::write_null(ret);
                return;
            }
            if value::arg_bool(args, 0, false) {
                value::write_mdata_copy(ret, &args[1]);
            } else {
                value::write_mdata_copy(ret, &args[2]);
            }
}

pub(crate) fn choose_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    use crate::runtime::value;
            if args.len() < 2 {
                value::write_null(ret);
                edk::host::report_error("“多项选择”命令的索引值超出范围");
                return;
            }
            let idx = value::arg_i32(args, 0, 0);
            if idx >= 1 && (idx as usize) < args.len() {
                value::write_mdata_copy(ret, &args[idx as usize]);
            } else {
                value::write_null(ret);
                edk::host::report_error("“多项选择”命令的索引值超出范围");
            }
}

pub(crate) fn get_data_type_size(arg1: i32) -> i32 {
    match arg1 {
        1 => 1,
        2 => 2,
        3 | 5 | 7 => 4,
        9 => core::mem::size_of::<usize>() as i32,
        4 | 6 | 8 => 8,
        _ => 0,
    }
}

pub(crate) fn rgb_color(r: i32, g: i32, b: i32) -> i32 {
    (((r as u32) & 0xFF) | (((g as u32) & 0xFF) << 8) | (((b as u32) & 0xFF) << 16)) as i32
}

pub(crate) fn is_sub_ptr_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    use crate::runtime::value;
            let valid = args
                .first()
                .map(|a| {
                    let slot = value::copy_slot(a);
                    slot.dt_data_type == SDT_SUB_PTR && unsafe { slot.value.sub_code_adr != 0 }
                })
                .unwrap_or(false);
            value::write_bool(ret, valid);
}

pub(crate) fn write_mem_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    use crate::runtime::value;
            value::write_null(ret);
            if args.len() < 2 {
                return;
            }
            let dst_addr = crate::commands::ert_bin::read_ptr_arg(args, 1);
            if dst_addr == 0 {
                return;
            }
            let dst = dst_addr as *mut u8;
            let slot0 = value::copy_slot(&args[0]);
            let val0 = slot0.value;
            let is_ary = value::is_array_dt(slot0.dt_data_type);
            let dt = value::base_data_type(slot0.dt_data_type);
            let (src_ptr, mut size): (*const u8, usize) = if is_ary {
                if dt != SDT_BYTE {
                    return;
                }
                unsafe {
                    match value::parse_array_header(val0.ary_data) {
                        Some(h) if h.total_elems > 0 => (h.data_ptr as *const u8, h.total_elems),
                        _ => return,
                    }
                }
            } else if dt == SDT_BIN {
                let b = unsafe { value::read_bytes(&slot0) };
                (b.as_ptr(), b.len())
            } else if dt == SDT_TEXT {
                unsafe {
                    let p = val0.text_ptr;
                    if p.is_null() {
                        (b"\0".as_ptr(), 1)
                    } else {
                        let len = core::ffi::CStr::from_ptr(p).to_bytes_with_nul().len();
                        (p as *const u8, len)
                    }
                }
            } else {
                let sz = value::sys_primitive_byte_size(dt);
                if sz == 0 {
                    return;
                }
                ((&val0 as *const MDataValue) as *const u8, sz)
            };
            if args.len() >= 3 && !value::is_empty_arg(args, 2) {
                let cap = value::arg_i32(args, 2, -1);
                if cap < -1 {
                    return;
                }
                if cap >= 0 {
                    size = size.min(cap as usize);
                }
            }
            if !src_ptr.is_null() && size > 0 {
                unsafe { core::ptr::copy_nonoverlapping(src_ptr, dst, size) };
            }
}

pub(crate) fn clone_const_data_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(src) = args.first() else {
            value::write_null(ret);
            return;
        };
        let slot = value::copy_slot(src);
        if value::is_array_dt(slot.dt_data_type) {
            let base_dt = value::base_data_type(slot.dt_data_type);
            let elem_size = value::sys_data_type_size(base_dt);
            let src_ary = value::read_array_data_ptr(&slot);
            unsafe {
                let Some(hdr) = value::parse_array_header(src_ary) else {
                    value::write_null(ret);
                    return;
                };
                let (new_ary, new_data) = value::alloc_array_raw(&hdr.dims, elem_size);
                if new_ary.is_null() {
                    value::write_null(ret);
                    return;
                }
                for i in 0..hdr.total_elems {
                    let src_elem = hdr.data_ptr.add(i * elem_size);
                    let dst_elem = new_data.add(i * elem_size);
                    value::clone_array_element(dst_elem, src_elem, base_dt, elem_size);
                }
                value::write_array_raw(ret, base_dt, new_ary);
            }
        } else {
            value::write_mdata_copy(ret, &slot);
        }
}

pub(crate) fn alloc_runtime_mem(size: usize, zero_fill: bool) -> usize {
    if size == 0 {
        return 0;
    }
    let ptr = if edk::host::get_notify_sys().is_some() {
        edk::host::notify(NotifySys::NRS_MALLOC, size, 1)
    } else {
        let Ok(sz32) = u32::try_from(size) else {
            return 0;
        };
        crate::runtime::core_app::krnl_malloc_no_check(sz32) as usize
    };
    if ptr == 0 {
        return 0;
    }
    if zero_fill {
        unsafe { ptr::write_bytes(ptr as *mut u8, 0, size) };
    }
    ptr
}

pub(crate) fn free_runtime_mem(addr: usize) {
    if addr == 0 {
        return;
    }
    if edk::host::get_notify_sys().is_some() {
        let _ = edk::host::notify(NotifySys::NRS_MFREE, addr, 0);
    } else {
        crate::runtime::core_app::krnl_free(addr as *mut core::ffi::c_void);
    }
}

pub(crate) fn fn_alloc_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let size = value::arg_i32(args, 0, 0);
    if size <= 0 {
        value::write_intptr(ret, 0);
        return;
    }
    let zero_fill = value::arg_bool(args, 1, false);
    let addr = alloc_runtime_mem(size as usize, zero_fill);
    value::write_intptr(ret, addr as isize);
}

pub(crate) fn fn_free_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let addr = crate::commands::ert_bin::read_ptr_arg(args, 0);
    free_runtime_mem(addr);
}

fn format_trace_float(v: f64) -> String {
    if v.is_finite() {
        format!("{v:.6}")
    } else {
        value::double_to_text(v)
    }
}

fn append_trace_bin(out: &mut String, bytes: &[u8]) {
    use core::fmt::Write as _;
    out.push_str("字节集:");
    let _ = write!(out, "{}{{", bytes.len());
    for (i, &b) in bytes.iter().enumerate() {
        if i > 0 {
            out.push(',');
        }
        let _ = write!(out, "{b}");
    }
    out.push('}');
}

fn append_trace_scalar(out: &mut String, slot: &MDataInf) {
    use core::fmt::Write as _;
    let val = slot.value;
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => {
                let _ = write!(out, "{}", val.byte_val);
            }
            SDT_SHORT => {
                let _ = write!(out, "{}", val.short_val);
            }
            SDT_INT => {
                let _ = write!(out, "{}", val.int_val);
            }
            SDT_INT64 => {
                let _ = write!(out, "{}", val.int64_val);
            }
            SDT_UINT16 => {
                let _ = write!(out, "{}", val.uint16_val);
            }
            SDT_UINT32 => {
                let _ = write!(out, "{}", val.uint_val);
            }
            SDT_UINT64 => {
                let _ = write!(out, "{}", val.uint64_val);
            }
            SDT_INT_PTR => {
                let _ = write!(out, "{}", val.intptr_val);
            }
            SDT_PTR => {
                let _ = write!(out, "{}", val.uintptr_val);
            }
            SDT_FLOAT => out.push_str(&format_trace_float(val.float_val as f64)),
            SDT_DOUBLE => out.push_str(&format_trace_float(val.double_val)),
            SDT_BOOL => out.push_str(if val.bool_val != 0 { "真" } else { "假" }),
            SDT_DATE_TIME => {
                out.push('[');
                out.push_str(&datetime::format_datetime_utf8(val.date_val, 1));
                out.push(']');
            }
            SDT_TEXT => {
                out.push('“');
                out.push_str(&value::read_text_lossy(slot));
                out.push('”');
            }
            SDT_BIN => append_trace_bin(out, value::read_bytes(slot)),
            SDT_SUB_PTR => {
                let _ = write!(out, "(子程序地址:{})", val.sub_code_adr as isize);
            }
            SDT_NULL => out.push_str("(空)"),
            JSON_DATA_TYPE | 52 => {
                out.push_str(&crate::runtime::json::format_compound_json(val.compound_data));
            }
            _ => out.push_str("(?未知?)"),
        }
    }
}

unsafe fn append_trace_array_elem(out: &mut String, elem_dt: DataType, data: *const u8, index: usize) {
    use core::fmt::Write as _;
    match elem_dt {
        SDT_BYTE => {
            let v = ptr::read_unaligned(data.add(index));
            let _ = write!(out, "{v}");
        }
        SDT_SHORT => {
            let v = ptr::read_unaligned((data as *const i16).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT => {
            let v = ptr::read_unaligned((data as *const i32).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT64 => {
            let v = ptr::read_unaligned((data as *const i64).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT16 => {
            let v = ptr::read_unaligned((data as *const u16).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT32 => {
            let v = ptr::read_unaligned((data as *const u32).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_UINT64 => {
            let v = ptr::read_unaligned((data as *const u64).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_INT_PTR => {
            let v = ptr::read_unaligned((data as *const isize).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_PTR => {
            let v = ptr::read_unaligned((data as *const usize).add(index));
            let _ = write!(out, "{v}");
        }
        SDT_FLOAT => {
            let v = ptr::read_unaligned((data as *const f32).add(index));
            out.push_str(&format_trace_float(v as f64));
        }
        SDT_DOUBLE => {
            let v = ptr::read_unaligned((data as *const f64).add(index));
            out.push_str(&format_trace_float(v));
        }
        SDT_BOOL => {
            let v = ptr::read_unaligned((data as *const i32).add(index));
            out.push_str(if v != 0 { "真" } else { "假" });
        }
        SDT_DATE_TIME => {
            let v = ptr::read_unaligned((data as *const f64).add(index));
            out.push('[');
            out.push_str(&datetime::format_datetime_utf8(v, 1));
            out.push(']');
        }
        SDT_TEXT => {
            let p = ptr::read_unaligned((data as *const *const c_char).add(index));
            out.push('“');
            if !p.is_null() {
                out.push_str(&core::ffi::CStr::from_ptr(p).to_string_lossy());
            }
            out.push('”');
        }
        SDT_BIN => {
            let p = ptr::read_unaligned((data as *const *const Byte).add(index));
            append_trace_bin(out, edk::marshal::bin_to_slice(p));
        }
        SDT_SUB_PTR => {
            let addr = ptr::read_unaligned((data as *const usize).add(index));
            let _ = write!(out, "(子程序地址:{})", addr as isize);
        }
        SDT_NULL => out.push_str("(空)"),
        _ => out.push_str("(?未知?)"),
    }
}

fn append_trace_array(out: &mut String, slot: &MDataInf) {
    use core::fmt::Write as _;
    out.push_str("数组:");
    let ary_ptr = value::read_array_data_ptr(slot);
    let Some(hdr) = (unsafe { value::parse_array_header(ary_ptr) }) else {
        out.push_str("0{}");
        return;
    };
    for (d, &len) in hdr.dims.iter().enumerate() {
        if d > 0 {
            out.push('*');
        }
        let _ = write!(out, "{len}");
    }
    out.push('{');
    let elem_dt = value::base_data_type(slot.dt_data_type);
    for i in 0..hdr.total_elems {
        if i > 0 {
            out.push(',');
        }
        unsafe {
            append_trace_array_elem(out, elem_dt, hdr.data_ptr, i);
        }
    }
    out.push('}');
}

pub(crate) fn format_trace_line(args: &[MDataInf]) -> String {
    let mut out = String::from("* ");
    for (i, arg) in args.iter().enumerate() {
        if i > 0 {
            out.push_str(" | ");
        }
        let slot = value::copy_slot(arg);
        if value::is_array_dt(slot.dt_data_type) {
            append_trace_array(&mut out, &slot);
        } else {
            append_trace_scalar(&mut out, &slot);
        }
    }
    out
}

pub(crate) fn fn_trace_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let line = format_trace_line(args);
    emit_debug_line(&line);
}

pub(crate) fn is_verify_zero_value(arg: &MDataInf) -> bool {
    let slot = value::copy_slot(arg);
    if value::is_array_dt(slot.dt_data_type) {
        return unsafe {
            value::parse_array_header(slot.value.ary_data)
                .map_or(0, |h| h.total_elems)
                == 0
        };
    }
    unsafe {
        match slot.dt_data_type {
            SDT_BYTE => slot.value.byte_val == 0,
            SDT_SHORT => slot.value.short_val == 0,
            SDT_INT => slot.value.int_val == 0,
            SDT_INT64 => slot.value.int64_val == 0,
            SDT_UINT16 => slot.value.uint16_val == 0,
            SDT_UINT32 => slot.value.uint_val == 0,
            SDT_UINT64 => slot.value.uint64_val == 0,
            SDT_INT_PTR => slot.value.intptr_val == 0,
            SDT_PTR => slot.value.uintptr_val == 0,
            SDT_FLOAT => (slot.value.float_val as f64).abs() < 0.00001,
            SDT_DOUBLE => slot.value.double_val.abs() < 0.00001,
            SDT_DATE_TIME => slot.value.date_val.abs() < 0.00001,
            SDT_BOOL => slot.value.bool_val == 0,
            SDT_TEXT => slot.value.text_ptr.is_null() || *slot.value.text_ptr == 0,
            SDT_BIN => value::read_bytes(&slot).is_empty(),
            SDT_SUB_PTR => slot.value.sub_code_adr == 0,
            SDT_NULL | _ => false,
        }
    }
}

fn trigger_verify_failure() {
    const MSG: &str = "* 执行“检查”命令时不能满足检查条件 *";
    emit_debug_line(MSG);
    #[cfg(windows)]
    {
        #[link(name = "kernel32")]
        extern "system" {
            fn IsDebuggerPresent() -> i32;
            fn DebugBreak();
        }
        unsafe {
            if IsDebuggerPresent() != 0 {
                DebugBreak();
            }
        }
    }
    #[cfg(not(windows))]
    {
        edk::host::report_error(MSG);
    }
}

pub(crate) fn fn_verify_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    if args.is_empty() {
        return;
    }
    let failed = args.iter().any(is_verify_zero_value);
    if !failed {
        return;
    }
    if edk::host::notify(NotifySys::NRS_GET_PRG_TYPE, 0, 0)
        == ProgramType::DEBUG_RUN_VER.raw() as usize
    {
        trigger_verify_failure();
    }
}

pub(crate) fn fn_read_mem_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 2 {
        value::write_bool(ret, false);
        return;
    }
    let src_addr = crate::commands::ert_bin::read_ptr_arg(args, 0);
    if src_addr == 0 {
        value::write_bool(ret, false);
        return;
    }
    let cap = value::arg_i32(args, 2, -1);
    if cap == 0 || cap < -1 {
        value::write_bool(ret, false);
        return;
    }

    let slot1 = value::copy_slot(&args[1]);
    let is_ary = value::is_array_dt(slot1.dt_data_type);
    let dt = value::base_data_type(slot1.dt_data_type);
    let src = src_addr as *const u8;

    let ok = unsafe {
        if is_ary {
            if dt != SDT_BYTE {
                false
            } else {
                let ary_ptr = value::read_var_array_ptr(&slot1);
                if let Some(hdr) = value::parse_array_header(ary_ptr) {
                    let copy_len = if cap > 0 {
                        hdr.total_elems.min(cap as usize)
                    } else {
                        hdr.total_elems
                    };
                    if copy_len > 0 {
                        ptr::copy(src, hdr.data_ptr, copy_len);
                    }
                    true
                } else {
                    false
                }
            }
        } else if dt == SDT_BIN {
            if cap <= 0 {
                false
            } else {
                let pp = slot1.value.pp_bin;
                if pp.is_null() {
                    false
                } else {
                    let bytes = core::slice::from_raw_parts(src, cap as usize);
                    let cloned = edk::host::clone_bin(bytes);
                    if cloned.is_null() {
                        false
                    } else {
                        if !(*pp).is_null() {
                            edk::host::free(*pp as *mut core::ffi::c_void);
                        }
                        *pp = cloned;
                        true
                    }
                }
            }
        } else {
            let sz = value::sys_primitive_byte_size(dt);
            if sz == 0 {
                false
            } else {
                let dst = slot1.value.uintptr_val as *mut u8;
                if dst.is_null() {
                    false
                } else {
                    let copy_len = if cap > 0 { sz.min(cap as usize) } else { sz };
                    if copy_len < sz {
                        ptr::write_bytes(dst, 0, sz);
                    }
                    ptr::copy(src, dst, copy_len);
                    true
                }
            }
        }
    };
    value::write_bool(ret, ok);
}
