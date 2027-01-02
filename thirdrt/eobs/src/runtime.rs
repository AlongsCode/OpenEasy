//! EDK `MDataInf` 参数读写、原生 `JSON` 强类型互通与 `Arc` 对象槽助手。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::Arc;

use edk::abi::{
    JsonBox, JsonHandle, MDataInf, MDataValue, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE, SDT_BOOL,
    SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL,
    SDT_PTR, SDT_SHORT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

// ============================================================================
// 1. Object Slot Helpers (SDT_INT_PTR holding Arc<T>)
// ============================================================================

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
}

/// 读取易语言对象首个隐藏 `SDT_INT_PTR` 成员槽地址。
pub unsafe fn get_self_slot_ptr(self_arg: &MDataInf) -> *mut *mut c_void {
    let slot = ptr::read_unaligned(self_arg as *const MDataInf);
    let base = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return ptr::null_mut();
    }
    let p_obj = if (slot.dt_data_type & DT_IS_VAR) != 0 {
        let pp = slot.value.pp_compound_data;
        if pp.is_null() {
            return ptr::null_mut();
        }
        *pp
    } else {
        slot.value.compound_data
    };
    if p_obj.is_null() {
        return ptr::null_mut();
    }
    p_obj as *mut *mut c_void
}

pub unsafe fn set_arc_slot<T>(self_arg: &MDataInf, val: Arc<T>) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = Arc::into_raw(val) as *mut c_void;
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = ptr::null_mut();
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = *slot;
    if raw.is_null() {
        return None;
    }
    Arc::increment_strong_count(raw as *const T);
    Some(Arc::from_raw(raw as *const T))
}

/// `OBJECT_COPY` 在按位 memcpy 之后调用，`*dst` 为未持有的浅拷贝，不得先 drop。
pub unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    *dst = ptr::null_mut();
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        *dst = Arc::into_raw(arc) as *mut c_void;
    }
}

pub fn ensure_arc_slot_with<T>(self_arg: &MDataInf, init: impl FnOnce() -> Arc<T>) -> Arc<T> {
    if let Some(a) = unsafe { clone_arc_slot::<T>(self_arg) } {
        return a;
    }
    let fresh = init();
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

// ============================================================================
// 2. Safe MDataInf Readers & Writers
// ============================================================================

pub fn read_text(args: &[MDataInf], idx: usize) -> String {
    let Some(a) = slot_from_arg(args, idx) else {
        return String::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return String::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_text.is_null() {
                ptr::null()
            } else {
                *a.value.pp_text as *const c_char
            }
        } else {
            a.value.text_ptr as *const c_char
        };
        if p.is_null() {
            String::new()
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

pub fn read_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_text(args, idx))
}

/// 读取可选 JSON 参数：支持 `SDT_TEXT`（JSON 文本）或核心库原生 `JSON` (`0x00010034`) 对象。
pub fn read_json_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    if base == SDT_TEXT {
        return Some(read_text(args, idx));
    }
    if base == JSON_DATA_TYPE {
        if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
            let h = unsafe {
                if is_var
                    && !a.value.pp_compound_data.is_null()
                    && !(*a.value.pp_compound_data).is_null()
                {
                    (*((*a.value.pp_compound_data) as *const JsonBox)).handle
                } else if !a.value.compound_data.is_null() {
                    (*(a.value.compound_data as *const JsonBox)).handle
                } else {
                    ptr::null_mut()
                }
            };
            if !h.is_null() {
                let mut buf = Vec::<u8>::new();
                unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                        if !data.is_null() && !user.is_null() && len > 0 {
                            let out = &mut *(user as *mut Vec<u8>);
                            out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                        }
                    }));
                }
                unsafe {
                    (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                }
                return Some(String::from_utf8_lossy(&buf).into_owned());
            }
        }
    }
    None
}

pub fn read_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int
                } else {
                    a.value.int_val
                }
            }
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64 as i32
                } else {
                    a.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    *a.value.p_short as i32
                } else {
                    a.value.short_val as i32
                }
            }
            SDT_UINT16 => {
                if is_var && !a.value.p_uint16.is_null() {
                    *a.value.p_uint16 as i32
                } else {
                    a.value.uint16_val as i32
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    *a.value.p_byte as i32
                } else {
                    a.value.byte_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint as i32
                } else {
                    a.value.uint_val as i32
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    *a.value.p_intptr as i32
                } else {
                    a.value.intptr_val as i32
                }
            }
            _ => default,
        }
    }
}

pub fn read_f64(args: &[MDataInf], idx: usize, default: f64) -> f64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_DOUBLE | SDT_DATE_TIME => {
                if is_var && !a.value.p_double.is_null() {
                    *a.value.p_double
                } else {
                    a.value.double_val
                }
            }
            SDT_FLOAT => {
                (if is_var && !a.value.p_float.is_null() {
                    *a.value.p_float
                } else {
                    a.value.float_val
                }) as f64
            }
            SDT_INT => {
                (if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int
                } else {
                    a.value.int_val
                }) as f64
            }
            SDT_INT64 => {
                (if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64
                } else {
                    a.value.int64_val
                }) as f64
            }
            SDT_UINT32 => {
                (if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint
                } else {
                    a.value.uint_val
                }) as f64
            }
            SDT_UINT64 => {
                (if is_var && !a.value.p_uint64.is_null() {
                    *a.value.p_uint64
                } else {
                    a.value.uint64_val
                }) as f64
            }
            SDT_SHORT => {
                (if is_var && !a.value.p_short.is_null() {
                    *a.value.p_short
                } else {
                    a.value.short_val
                }) as f64
            }
            SDT_BYTE => {
                (if is_var && !a.value.p_byte.is_null() {
                    *a.value.p_byte
                } else {
                    a.value.byte_val
                }) as f64
            }
            _ => default,
        }
    }
}

pub fn read_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return default;
    }
    read_i32(args, idx, if default { 1 } else { 0 }) != 0
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BOOL;
    out.value.bool_val = if v { 1 } else { 0 };
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_TEXT;
    out.value.text_ptr = edk::host::clone_text(s);
    unsafe { ptr::write_unaligned(ret, out) };
}

/// 构造宿主分配的核心库原生 `JSON` (`0x00010034`) 返回值。
pub fn write_json_from_str(ret: *mut MDataInf, json_text: &str) {
    if ret.is_null() {
        return;
    }
    unsafe {
        let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        let mut val = MDataValue::zeroed();
        if !box_ptr.is_null() {
            *box_ptr = ptr::null_mut();
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                if !json_text.is_empty() {
                    let ok = (jvt.parse)(
                        box_ptr,
                        json_text.as_ptr() as *const c_char,
                        json_text.len(),
                        None,
                        ptr::null_mut(),
                    );
                    if ok == 0 && (*box_ptr).is_null() {
                        *box_ptr = (jvt.create_null)();
                    }
                } else {
                    *box_ptr = (jvt.create_null)();
                }
            }
            val.compound_data = box_ptr as *mut c_void;
        }
        let out = MDataInf {
            value: val,
            dt_data_type: JSON_DATA_TYPE,
        };
        ptr::write_unaligned(ret, out);
    }
}
