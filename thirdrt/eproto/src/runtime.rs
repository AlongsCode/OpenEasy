//! EDK ABI 参数读写、宿主内存封装、`PB消息` 对象槽位与线程局部最后错误状态。

use core::cell::RefCell;
use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::*;

use crate::wire::PbMessage;

thread_local! {
    static GLOBAL_LAST_ERROR: RefCell<String> = const { RefCell::new(String::new()) };
}

pub fn set_global_error(msg: impl Into<String>) {
    let s = msg.into();
    GLOBAL_LAST_ERROR.with(|cell| {
        *cell.borrow_mut() = s;
    });
}

pub fn clear_global_error() {
    GLOBAL_LAST_ERROR.with(|cell| {
        cell.borrow_mut().clear();
    });
}

pub fn get_global_error() -> String {
    GLOBAL_LAST_ERROR.with(|cell| cell.borrow().clone())
}

// ============================================================================
// PB消息 对象隐藏槽位（SDT_INT_PTR -> Box<PbMessage>）
// ============================================================================

#[inline]
pub fn copy_slot(arg: &MDataInf) -> MDataInf {
    unsafe { ptr::read_unaligned(arg as *const MDataInf) }
}

#[inline]
pub unsafe fn extract_obj_slot(arg: &MDataInf) -> *mut *mut PbMessage {
    let slot = copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        ptr::read_unaligned(slot.value.pp_compound_data)
    } else {
        slot.value.compound_data
    };
    box_ptr as *mut *mut PbMessage
}

/// 构造 `PB消息`（`OBJECT_CONSTRUCT`）：分配初始 `Box<PbMessage>` 写入隐藏槽。
pub fn ctor_pb_msg(args: &[MDataInf]) {
    let Some(a0) = args.first() else { return };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        ptr::write_unaligned(slot, Box::into_raw(Box::new(PbMessage::new())));
    }
}

/// 复制构造 `PB消息`（`OBJECT_COPY`）：深拷贝源消息，**绝不释放 `*dst`**（调用前编译器已浅拷贝字节）。
pub fn copy_pb_msg(args: &[MDataInf]) {
    if args.len() < 2 {
        return;
    }
    unsafe {
        let dst = extract_obj_slot(&args[0]);
        let src = extract_obj_slot(&args[1]);
        if dst.is_null() || src.is_null() || dst == src {
            return;
        }
        let sraw = ptr::read_unaligned(src);
        let cloned = if sraw.is_null() {
            PbMessage::new()
        } else {
            (*sraw).clone()
        };
        ptr::write_unaligned(dst, Box::into_raw(Box::new(cloned)));
    }
}

/// 析构 `PB消息`（`OBJECT_FREE`）：释放 `Box<PbMessage>` 并清零槽位。
pub fn dtor_pb_msg(args: &[MDataInf]) {
    let Some(a0) = args.first() else { return };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let raw = ptr::read_unaligned(slot);
        ptr::write_unaligned(slot, ptr::null_mut());
        if !raw.is_null() {
            drop(Box::from_raw(raw));
        }
    }
}

/// 借用可变 `PbMessage`（若未初始化则惰性分配）。
pub unsafe fn borrow_msg_mut<'a>(args: &[MDataInf], idx: usize) -> Option<&'a mut PbMessage> {
    let a = args.get(idx)?;
    let slot = extract_obj_slot(a);
    if slot.is_null() {
        return None;
    }
    let mut raw = ptr::read_unaligned(slot);
    if raw.is_null() {
        raw = Box::into_raw(Box::new(PbMessage::new()));
        ptr::write_unaligned(slot, raw);
    }
    Some(&mut *raw)
}

/// 借用只读 `PbMessage`。
pub unsafe fn borrow_msg_ref<'a>(args: &[MDataInf], idx: usize) -> Option<&'a PbMessage> {
    let a = args.get(idx)?;
    let slot = extract_obj_slot(a);
    if slot.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(slot);
    if raw.is_null() {
        return None;
    }
    Some(&*raw)
}

/// 分配单槽复合记录并返回 `local_type(0)` (`PB消息`)。
pub fn write_pb_msg(ret: *mut MDataInf, msg: PbMessage) {
    if ret.is_null() {
        return;
    }
    unsafe {
        let record = edk::host::alloc(size_of::<*mut PbMessage>());
        let mut out = MDataInf::zeroed();
        out.dt_data_type = local_type(0);
        if !record.is_null() {
            ptr::write_unaligned(record as *mut *mut PbMessage, Box::into_raw(Box::new(msg)));
            out.value.compound_data = record;
        }
        ptr::write_unaligned(ret, out);
    }
}

// ============================================================================
// 基础返回值写入助手
// ============================================================================

#[inline]
pub fn write_null(ret: *mut MDataInf) {
    if !ret.is_null() {
        unsafe {
            ptr::write_unaligned(ret, MDataInf::zeroed());
        }
    }
}

#[inline]
pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BOOL;
        out.value.bool_val = if v { 1 } else { 0 };
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT;
        out.value.int_val = v;
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_INT64;
        out.value.int64_val = v;
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_f32(ret: *mut MDataInf, v: f32) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_FLOAT;
        out.value.float_val = v;
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_f64(ret: *mut MDataInf, v: f64) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_DOUBLE;
        out.value.double_val = v;
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_text(ret: *mut MDataInf, s: &str) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_TEXT;
        out.value.text_ptr = edk::host::clone_text(s);
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BIN;
        out.value.bin_ptr = edk::host::clone_bin(data);
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

#[inline]
pub fn write_array_raw(ret: *mut MDataInf, elem_dt: DataType, ary_ptr: *mut c_void) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = (elem_dt & !DT_IS_ARY) | DT_IS_ARY;
        out.value.ary_data = ary_ptr;
        unsafe {
            ptr::write_unaligned(ret, out);
        }
    }
}

// ============================================================================
// 基础参数读取助手
// ============================================================================

pub fn arg_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_INT => {
                if is_var && !slot.value.p_int.is_null() {
                    *slot.value.p_int
                } else {
                    slot.value.int_val
                }
            }
            SDT_UINT32 => {
                (if is_var && !slot.value.p_uint.is_null() {
                    *slot.value.p_uint
                } else {
                    slot.value.uint_val
                }) as i32
            }
            SDT_SHORT => {
                (if is_var && !slot.value.p_short.is_null() {
                    *slot.value.p_short
                } else {
                    slot.value.short_val
                }) as i32
            }
            SDT_UINT16 => {
                (if is_var && !slot.value.p_uint16.is_null() {
                    *slot.value.p_uint16
                } else {
                    slot.value.uint16_val
                }) as i32
            }
            SDT_BYTE => {
                (if is_var && !slot.value.p_byte.is_null() {
                    *slot.value.p_byte
                } else {
                    slot.value.byte_val
                }) as i32
            }
            SDT_INT64 => {
                (if is_var && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                }) as i32
            }
            SDT_UINT64 => {
                (if is_var && !slot.value.p_uint64.is_null() {
                    *slot.value.p_uint64
                } else {
                    slot.value.uint64_val
                }) as i32
            }
            SDT_INT_PTR => {
                (if is_var && !slot.value.p_intptr.is_null() {
                    *slot.value.p_intptr
                } else {
                    slot.value.intptr_val
                }) as i32
            }
            SDT_PTR => {
                (if is_var && !slot.value.p_uintptr.is_null() {
                    *slot.value.p_uintptr
                } else {
                    slot.value.uintptr_val
                }) as i32
            }
            _ => default,
        }
    }
}

pub fn arg_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_INT64 => {
                if is_var && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                }
            }
            SDT_UINT64 => {
                (if is_var && !slot.value.p_uint64.is_null() {
                    *slot.value.p_uint64
                } else {
                    slot.value.uint64_val
                }) as i64
            }
            SDT_UINT32 => {
                (if is_var && !slot.value.p_uint.is_null() {
                    *slot.value.p_uint
                } else {
                    slot.value.uint_val
                }) as i64
            }
            SDT_INT_PTR => {
                (if is_var && !slot.value.p_intptr.is_null() {
                    *slot.value.p_intptr
                } else {
                    slot.value.intptr_val
                }) as i64
            }
            SDT_PTR => {
                (if is_var && !slot.value.p_uintptr.is_null() {
                    *slot.value.p_uintptr
                } else {
                    slot.value.uintptr_val
                }) as i64
            }
            _ => arg_i32(args, idx, default as i32) as i64,
        }
    }
}

pub fn arg_f32(args: &[MDataInf], idx: usize, default: f32) -> f32 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_FLOAT => {
                if is_var && !slot.value.p_float.is_null() {
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                }
            }
            SDT_DOUBLE => {
                (if is_var && !slot.value.p_double.is_null() {
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                }) as f32
            }
            SDT_INT | SDT_INT64 | SDT_SHORT | SDT_BYTE | SDT_UINT32 | SDT_UINT64 => {
                arg_i64(args, idx, default as i64) as f32
            }
            _ => default,
        }
    }
}

pub fn arg_f64(args: &[MDataInf], idx: usize, default: f64) -> f64 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_DOUBLE => {
                if is_var && !slot.value.p_double.is_null() {
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                }
            }
            SDT_FLOAT => {
                (if is_var && !slot.value.p_float.is_null() {
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                }) as f64
            }
            SDT_INT | SDT_INT64 | SDT_SHORT | SDT_BYTE | SDT_UINT32 | SDT_UINT64 => {
                arg_i64(args, idx, default as i64) as f64
            }
            _ => default,
        }
    }
}

pub fn arg_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = args.get(idx) else {
        return default;
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default;
    }
    unsafe {
        match base {
            SDT_BOOL => {
                let v = if is_var && !slot.value.p_bool.is_null() {
                    *slot.value.p_bool
                } else {
                    slot.value.bool_val
                };
                v != 0
            }
            _ => arg_i64(args, idx, if default { 1 } else { 0 }) != 0,
        }
    }
}

pub fn arg_text_lossy(args: &[MDataInf], idx: usize, default: &str) -> String {
    let Some(a) = args.get(idx) else {
        return default.to_string();
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base == SDT_NULL {
        return default.to_string();
    }
    if base != SDT_TEXT {
        return default.to_string();
    }
    unsafe {
        let ptr_ch: *const c_char = if is_var {
            if slot.value.pp_text.is_null() {
                ptr::null()
            } else {
                *slot.value.pp_text
            }
        } else {
            slot.value.text_ptr
        };
        if ptr_ch.is_null() {
            String::new()
        } else {
            CStr::from_ptr(ptr_ch).to_string_lossy().into_owned()
        }
    }
}

pub fn arg_bin_slice<'a>(args: &'a [MDataInf], idx: usize) -> &'a [u8] {
    let Some(a) = args.get(idx) else {
        return &[];
    };
    let slot = copy_slot(a);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_BIN {
        return &[];
    }
    unsafe {
        let raw = if is_var {
            if slot.value.pp_bin.is_null() {
                ptr::null()
            } else {
                *slot.value.pp_bin
            }
        } else {
            slot.value.bin_ptr
        };
        edk::marshal::bin_to_slice(raw)
    }
}
