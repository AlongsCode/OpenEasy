//! `对象存储客户端` 对象槽管理与 `MDataInf` 参数/返回值编解码辅助。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::Arc;

use edk::abi::*;
use serde_json::Value;

use crate::client::S3ClientInner;

pub(super) const OS_WL: CommandState =
    CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
pub(super) const OS_WL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw(),
);

#[inline]
fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
}

unsafe fn get_self_slot_ptr(self_arg: &MDataInf) -> *mut *mut c_void {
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

pub(super) unsafe fn set_arc_slot<T>(self_arg: &MDataInf, val: Arc<T>) {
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

pub(super) unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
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

unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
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
pub(super) unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    *dst = ptr::null_mut();
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        *dst = Arc::into_raw(arc) as *mut c_void;
    }
}

#[inline]
pub(super) fn ensure_client(self_arg: &MDataInf) -> Arc<S3ClientInner> {
    if let Some(a) = unsafe { clone_arc_slot::<S3ClientInner>(self_arg) } {
        return a;
    }
    let fresh = Arc::new(S3ClientInner::new());
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

pub(super) fn read_text(args: &[MDataInf], idx: usize) -> String {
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

pub(super) fn read_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_text(args, idx))
}

pub(super) fn read_bin(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_BIN {
        return Vec::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_bin.is_null() {
                ptr::null()
            } else {
                *a.value.pp_bin as *const u8
            }
        } else {
            a.value.bin_ptr as *const u8
        };
        if p.is_null() {
            return Vec::new();
        }
        let len = ptr::read_unaligned(p.add(4) as *const i32);
        if len <= 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(p.add(8), len as usize).to_vec()
        }
    }
}

fn read_i32_opt(args: &[MDataInf], idx: usize) -> Option<i32> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
            SDT_INT | SDT_BOOL => Some(if is_var && !a.value.p_int.is_null() {
                *a.value.p_int
            } else {
                a.value.int_val
            }),
            SDT_INT64 => Some(if is_var && !a.value.p_int64.is_null() {
                *a.value.p_int64 as i32
            } else {
                a.value.int64_val as i32
            }),
            SDT_UINT32 => Some(if is_var && !a.value.p_uint.is_null() {
                *a.value.p_uint as i32
            } else {
                a.value.uint_val as i32
            }),
            SDT_SHORT => Some(if is_var && !a.value.p_short.is_null() {
                *a.value.p_short as i32
            } else {
                a.value.short_val as i32
            }),
            SDT_UINT16 => Some(if is_var && !a.value.p_uint16.is_null() {
                *a.value.p_uint16 as i32
            } else {
                a.value.uint16_val as i32
            }),
            SDT_BYTE => Some(if is_var && !a.value.p_byte.is_null() {
                *a.value.p_byte as i32
            } else {
                a.value.byte_val as i32
            }),
            _ => None,
        }
    }
}

pub(super) fn read_opt_positive_i32(args: &[MDataInf], idx: usize) -> Option<i32> {
    read_i32_opt(args, idx).filter(|&v| v > 0)
}

pub(super) fn read_bool_opt(args: &[MDataInf], idx: usize) -> Option<bool> {
    read_i32_opt(args, idx).map(|v| v != 0)
}

#[inline]
pub(super) fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BOOL;
    out.value.bool_val = if v { 1 } else { 0 };
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub(super) fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT64;
    out.value.int64_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub(super) fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_TEXT;
    out.value.text_ptr = edk::host::clone_text(s);
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub(super) fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BIN;
    out.value.bin_ptr = edk::host::clone_bin(data);
    unsafe { ptr::write_unaligned(ret, out) };
}

/// 构造宿主分配的核心库原生 `JSON` (`JSON_DATA_TYPE`) 返回值。
pub(super) fn write_json_value(ret: *mut MDataInf, val: &Value) {
    if ret.is_null() {
        return;
    }
    let json_text = serde_json::to_string(val).unwrap_or_else(|_| "null".to_string());
    unsafe {
        let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        let mut mv = MDataValue::zeroed();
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
            mv.compound_data = box_ptr as *mut c_void;
        }
        let out = MDataInf {
            value: mv,
            dt_data_type: JSON_DATA_TYPE,
        };
        ptr::write_unaligned(ret, out);
    }
}
