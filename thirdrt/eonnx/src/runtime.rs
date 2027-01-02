//! EDK `MDataInf` 编解码助手、`Arc<T>` 复合对象生命周期与共享 Tokio 异步运行时。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::{Arc, OnceLock};

use edk::abi::*;
use serde_json::Value;

pub const OS_ALL: CommandState = CommandState(
    CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw() | CommandState::OS_ANDROID.raw(),
);

pub const OS_ALL_ASYNC_FALLIBLE: CommandState = CommandState(
    CommandState::ASYNC.raw()
        | CommandState::FALLIBLE.raw()
        | CommandState::OS_WIN.raw()
        | CommandState::OS_LINUX.raw()
        | CommandState::OS_ANDROID.raw(),
);

/// 获取支持库共享多线程 Tokio 运行时（用于 `@异步` 推理卸载，绝不阻塞 UI 线程）。
pub fn shared_runtime() -> &'static tokio::runtime::Runtime {
    static RT: OnceLock<tokio::runtime::Runtime> = OnceLock::new();
    RT.get_or_init(|| {
        tokio::runtime::Builder::new_multi_thread()
            .worker_threads(2)
            .thread_name("eonnx-rt")
            .enable_all()
            .build()
            .expect("failed to initialize eonnx tokio runtime")
    })
}

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|a| unsafe { ptr::read_unaligned(a as *const MDataInf) })
}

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

pub fn ensure_arc_slot<T, F: FnOnce() -> T>(self_arg: &MDataInf, init: F) -> Arc<T> {
    if let Some(existing) = unsafe { clone_arc_slot::<T>(self_arg) } {
        return existing;
    }
    let created = Arc::new(init());
    unsafe { set_arc_slot(self_arg, Arc::clone(&created)) };
    created
}

/// `OBJECT_COPY` 在按位 memcpy 之后调用，`*dst` 为浅拷贝，不得先 drop。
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

pub fn write_arc_compound_ret<T>(ret: *mut MDataInf, type_id: DataType, val: Arc<T>) {
    if ret.is_null() {
        return;
    }
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        unsafe {
            ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        }
        out.value.compound_data = box_ptr as *mut c_void;
    }
    unsafe { ptr::write_unaligned(ret, out) };
}

pub unsafe fn complete_arc_compound_task<T>(
    avt: &AsyncVTable,
    tid: i64,
    type_id: DataType,
    val: Arc<T>,
) {
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        out.value.compound_data = box_ptr as *mut c_void;
    }
    (avt.complete_mdata)(tid, &out);
}

pub unsafe fn complete_async_error(
    avt: &AsyncVTable,
    tid: i64,
    code: i32,
    msg: &str,
    src: &str,
) {
    let code_norm = if code == 0 { -1 } else { code };
    if (avt.struct_size as usize) >= size_of::<AsyncVTable>() {
        (avt.complete_error_trace)(
            tid,
            code_norm,
            msg.as_ptr(),
            msg.len(),
            src.as_ptr(),
            src.len(),
            src.as_ptr(),
            src.len(),
        );
    } else {
        (avt.complete_error)(
            tid,
            code_norm,
            msg.as_ptr(),
            msg.len(),
            src.as_ptr(),
            src.len(),
        );
    }
}

pub fn read_text_bytes<'a>(args: &'a [MDataInf], idx: usize) -> &'a [u8] {
    let Some(a) = slot_from_arg(args, idx) else {
        return &[];
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return &[];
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
            &[]
        } else {
            CStr::from_ptr(p).to_bytes()
        }
    }
}

pub fn read_text(args: &[MDataInf], idx: usize) -> String {
    let bytes = read_text_bytes(args, idx);
    if bytes.is_empty() {
        String::new()
    } else {
        String::from_utf8_lossy(bytes).into_owned()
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

pub fn read_bin(args: &[MDataInf], idx: usize) -> Vec<u8> {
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

pub fn read_json_bytes(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_TEXT {
        return read_text_bytes(args, idx).to_vec();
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
                let mut buf = Vec::<u8>::with_capacity(128);
                unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                        if !data.is_null() && !user.is_null() && len > 0 {
                            let (out, bytes) = unsafe {
                                (
                                    &mut *(user as *mut Vec<u8>),
                                    slice::from_raw_parts(data as *const u8, len),
                                )
                            };
                            out.extend_from_slice(bytes);
                        }
                    }));
                }
                unsafe {
                    (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                }
                return buf;
            }
        }
    }
    Vec::new()
}

pub fn read_json_value(args: &[MDataInf], idx: usize) -> Option<Value> {
    let bytes = read_json_bytes(args, idx);
    if bytes.is_empty() {
        return None;
    }
    serde_json::from_slice(&bytes).ok()
}

pub fn read_i32_opt(args: &[MDataInf], idx: usize) -> Option<i32> {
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
            SDT_BYTE => Some(if is_var && !a.value.p_byte.is_null() {
                *a.value.p_byte as i32
            } else {
                a.value.byte_val as i32
            }),
            _ => None,
        }
    }
}

pub fn read_i64_opt(args: &[MDataInf], idx: usize) -> Option<i64> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
            SDT_INT64 => Some(if is_var && !a.value.p_int64.is_null() {
                *a.value.p_int64
            } else {
                a.value.int64_val
            }),
            SDT_INT | SDT_BOOL => Some(if is_var && !a.value.p_int.is_null() {
                *a.value.p_int as i64
            } else {
                a.value.int_val as i64
            }),
            SDT_UINT64 => Some(if is_var && !a.value.p_uint64.is_null() {
                *a.value.p_uint64 as i64
            } else {
                a.value.uint64_val as i64
            }),
            SDT_UINT32 => Some(if is_var && !a.value.p_uint.is_null() {
                *a.value.p_uint as i64
            } else {
                a.value.uint_val as i64
            }),
            _ => None,
        }
    }
}

pub fn read_f64_opt(args: &[MDataInf], idx: usize) -> Option<f64> {
    let a = slot_from_arg(args, idx)?;
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
            SDT_DOUBLE => Some(if is_var && !a.value.p_double.is_null() {
                *a.value.p_double
            } else {
                a.value.double_val
            }),
            SDT_FLOAT => Some(if is_var && !a.value.p_float.is_null() {
                *a.value.p_float as f64
            } else {
                a.value.float_val as f64
            }),
            SDT_INT => Some(if is_var && !a.value.p_int.is_null() {
                *a.value.p_int as f64
            } else {
                a.value.int_val as f64
            }),
            SDT_INT64 => Some(if is_var && !a.value.p_int64.is_null() {
                *a.value.p_int64 as f64
            } else {
                a.value.int64_val as f64
            }),
            _ => None,
        }
    }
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
pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT;
    out.value.int_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT64;
    out.value.int64_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

#[inline]
pub fn write_f64(ret: *mut MDataInf, v: f64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_DOUBLE;
    out.value.double_val = v;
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

#[inline]
pub fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BIN;
    out.value.bin_ptr = edk::host::clone_bin(data);
    unsafe { ptr::write_unaligned(ret, out) };
}

pub fn write_json_value(ret: *mut MDataInf, val: &Value) {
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
