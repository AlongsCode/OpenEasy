//! 统一数据库支持库运行时辅助：
//! - 幂等 Tokio 单例（`ClientPool` 档位）与 `rustls` Ring Provider 初始化
//! - 线程安全的 `SDT_INT_PTR` 对象句柄槽位 (`Arc<T>`) 管理与生命周期宏
//! - 安全的 `MDataInf` 参数读写与 `@异步`/`@可错误` 任务桥接

use core::ffi::{c_char, c_void, CStr};
use core::future::Future;
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;

use edk::abi::{
    DataType, JsonBox, JsonHandle, MDataInf, MDataValue, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE,
    SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64,
    SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};

static SHUTTING_DOWN: AtomicBool = AtomicBool::new(false);

pub fn mark_shutdown() {
    SHUTTING_DOWN.store(true, Ordering::Release);
}

pub fn is_shutdown() -> bool {
    SHUTTING_DOWN.load(Ordering::Acquire)
}

/// 幂等初始化并返回本支持库共享 Tokio 运行时（`ClientPool` 档位）。
#[inline]
pub fn tokio_rt() -> &'static tokio::runtime::Runtime {
    edk::tokio_rt::init_idempotent("esql-tokio", edk::tokio_rt::RuntimeProfile::ClientPool)
}

/// 幂等注册 `rustls` Ring 默认加密提供程序（供 MySQL / PostgreSQL TLS 使用）。
#[inline]
pub fn ensure_rustls_provider() {
    edk::tokio_rt::ensure_rustls_ring_provider();
}

/// 在本支持库的单例 Tokio 运行时上同步阻塞执行 Future。
#[inline]
pub fn block_on<F: Future>(fut: F) -> F::Output {
    let _ = tokio_rt();
    edk::tokio_rt::block_on(fut)
}

/// 启动 `@异步` + `@可错误` 逻辑型任务。
pub fn spawn_async_fallible_bool<F>(source: &'static str, fut: F) -> i64
where
    F: Future<Output = Result<bool, (i32, String)>> + Send + 'static,
{
    let _ = tokio_rt();
    edk::tokio_rt::spawn_async_fallible(source, fut, |task, ok| {
        task.complete_bool(ok);
    })
}

/// 启动 `@异步` + `@可错误` 整数型任务（通过 `AsyncVTable::complete_mdata` 回传 `SDT_INT`）。
pub fn spawn_async_fallible_i32<F>(source: &'static str, fut: F) -> i64
where
    F: Future<Output = Result<i32, (i32, String)>> + Send + 'static,
{
    let _ = tokio_rt();
    edk::tokio_rt::spawn_async_fallible(source, fut, |task, val| {
        if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
            let mut result = MDataInf::zeroed();
            result.dt_data_type = SDT_INT;
            result.value.int_val = val;
            unsafe { (avt.complete_mdata)(task.id(), &result) };
        }
    })
}

/// 启动 `@异步` + `@可错误` 长整数型任务。
pub fn spawn_async_fallible_i64<F>(source: &'static str, fut: F) -> i64
where
    F: Future<Output = Result<i64, (i32, String)>> + Send + 'static,
{
    let _ = tokio_rt();
    edk::tokio_rt::spawn_async_fallible(source, fut, |task, val| {
        task.complete_i64(val);
    })
}

/// 启动 `@异步` + `@可错误` 文本型任务（通过 `AsyncVTable::complete_text_utf8` 回传 UTF-8）。
pub fn spawn_async_fallible_text<F>(source: &'static str, fut: F) -> i64
where
    F: Future<Output = Result<String, (i32, String)>> + Send + 'static,
{
    let _ = tokio_rt();
    edk::tokio_rt::spawn_async_fallible(source, fut, |task, text| {
        if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
            unsafe { (avt.complete_text_utf8)(task.id(), text.as_ptr(), text.len()) };
        }
    })
}

// ============================================================================
// SDT_INT_PTR Object Slot Helpers
// ============================================================================

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx)
        .map(|r| unsafe { ptr::read_unaligned(r as *const MDataInf) })
}

/// 获取对象隐藏成员槽位地址（全部对象的首个隐藏成员均为 `SDT_INT_PTR`）。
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
        ptr::read_unaligned(pp)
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
    let old = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, Arc::into_raw(val) as *mut c_void);
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = ptr::read_unaligned(slot);
    ptr::write_unaligned(slot, ptr::null_mut());
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(slot);
    if raw.is_null() {
        return None;
    }
    Arc::increment_strong_count(raw as *const T);
    Some(Arc::from_raw(raw as *const T))
}

/// `OBJECT_COPY` 在按位 memcpy 之后调用，`*dst` 是未持有引用计数的浅拷贝，不能先 drop。
pub unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    ptr::write_unaligned(dst, ptr::null_mut());
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        ptr::write_unaligned(dst, Arc::into_raw(arc) as *mut c_void);
    }
}

pub fn ensure_arc_slot<T>(self_arg: &MDataInf, init: impl FnOnce() -> T) -> Arc<T> {
    if let Some(a) = unsafe { clone_arc_slot::<T>(self_arg) } {
        return a;
    }
    let fresh = Arc::new(init());
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

/// 将 `Arc<T>` 封装为单隐藏槽位支持库对象返回值（通过 `edk::host::alloc` 分配盒子）。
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

// ============================================================================
// Safe MDataInf Readers & Writers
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
                ptr::read_unaligned(a.value.pp_text) as *const c_char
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

/// 读取 `SDT_TEXT` 或核心库原生 `JSON` 句柄作为 JSON 文本（省略则返回 `None`）。
pub fn read_json_or_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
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
                if is_var && !a.value.pp_compound_data.is_null() {
                    let b = ptr::read_unaligned(a.value.pp_compound_data);
                    if b.is_null() {
                        ptr::null_mut()
                    } else {
                        ptr::read_unaligned(b as *const JsonBox).handle
                    }
                } else if !a.value.compound_data.is_null() {
                    ptr::read_unaligned(a.value.compound_data as *const JsonBox).handle
                } else {
                    ptr::null_mut()
                }
            };
            if !h.is_null() {
                let mut buf = Vec::<u8>::new();
                unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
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
                    ptr::read_unaligned(a.value.p_int)
                } else {
                    a.value.int_val
                }
            }
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    ptr::read_unaligned(a.value.p_int64) as i32
                } else {
                    a.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    ptr::read_unaligned(a.value.p_short) as i32
                } else {
                    a.value.short_val as i32
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    ptr::read_unaligned(a.value.p_byte) as i32
                } else {
                    a.value.byte_val as i32
                }
            }
            SDT_UINT16 => {
                if is_var && !a.value.p_uint16.is_null() {
                    ptr::read_unaligned(a.value.p_uint16) as i32
                } else {
                    a.value.uint16_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    ptr::read_unaligned(a.value.p_uint) as i32
                } else {
                    a.value.uint_val as i32
                }
            }
            SDT_INT_PTR | SDT_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    ptr::read_unaligned(a.value.p_intptr) as i32
                } else {
                    a.value.intptr_val as i32
                }
            }
            _ => default,
        }
    }
}

pub fn read_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    ptr::read_unaligned(a.value.p_int64)
                } else {
                    a.value.int64_val
                }
            }
            SDT_UINT64 => {
                if is_var && !a.value.p_uint64.is_null() {
                    ptr::read_unaligned(a.value.p_uint64) as i64
                } else {
                    a.value.uint64_val as i64
                }
            }
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    ptr::read_unaligned(a.value.p_int) as i64
                } else {
                    a.value.int_val as i64
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    ptr::read_unaligned(a.value.p_uint) as i64
                } else {
                    a.value.uint_val as i64
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    ptr::read_unaligned(a.value.p_short) as i64
                } else {
                    a.value.short_val as i64
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    ptr::read_unaligned(a.value.p_byte) as i64
                } else {
                    a.value.byte_val as i64
                }
            }
            SDT_INT_PTR | SDT_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    ptr::read_unaligned(a.value.p_intptr) as i64
                } else {
                    a.value.intptr_val as i64
                }
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                if is_var && !a.value.p_double.is_null() {
                    ptr::read_unaligned(a.value.p_double) as i64
                } else {
                    a.value.double_val as i64
                }
            }
            SDT_FLOAT => {
                if is_var && !a.value.p_float.is_null() {
                    ptr::read_unaligned(a.value.p_float) as i64
                } else {
                    a.value.float_val as i64
                }
            }
            _ => default,
        }
    }
}

pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_BOOL;
    out.value.bool_val = if v { 1 } else { 0 };
    unsafe { ptr::write_unaligned(ret, out) };
}

pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT;
    out.value.int_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_INT64;
    out.value.int64_val = v;
    unsafe { ptr::write_unaligned(ret, out) };
}

pub fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let p = edk::host::clone_text(s);
    let mut out = MDataInf::zeroed();
    out.dt_data_type = SDT_TEXT;
    out.value.text_ptr = p;
    unsafe { ptr::write_unaligned(ret, out) };
}

pub fn write_null(ret: *mut MDataInf) {
    if ret.is_null() {
        return;
    }
    unsafe { ptr::write_unaligned(ret, MDataInf::zeroed()) };
}

/// 将 JSON 文本构造为核心库原生 `JSON` (`0x00010034`) 对象写入返回值。
/// 若解析失败或宿主未提供 `JsonVTable`，则写入空 JSON 盒子。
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

/// 从 `SDT_ALL` 通用参数槽位解码出的强类型值（供动态查询构造器使用）。
#[derive(Clone, Debug, PartialEq)]
pub enum DynamicArgValue {
    Null,
    Bool(bool),
    Int(i64),
    UInt(u64),
    Float(f64),
    Text(String),
    Bytes(Vec<u8>),
    Json(String),
}

/// 安全读取 `SDT_ALL` 通用参数（兼容省略、`DT_IS_VAR` 引用传参、基础标量、文本、字节集与原生 `JSON`）。
pub fn read_dynamic_arg(args: &[MDataInf], idx: usize) -> DynamicArgValue {
    let Some(a) = slot_from_arg(args, idx) else {
        return DynamicArgValue::Null;
    };
    if (a.dt_data_type & DT_IS_ARY) != 0 {
        return DynamicArgValue::Null;
    }
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => DynamicArgValue::Null,
            SDT_TEXT => DynamicArgValue::Text(read_text(args, idx)),
            JSON_DATA_TYPE => match read_json_or_text_opt(args, idx) {
                Some(j) => DynamicArgValue::Json(j),
                None => DynamicArgValue::Null,
            },
            SDT_BOOL => {
                let v = if is_var && !a.value.p_bool.is_null() {
                    ptr::read_unaligned(a.value.p_bool)
                } else {
                    a.value.bool_val
                };
                DynamicArgValue::Bool(v != 0)
            }
            SDT_BYTE => {
                let v = if is_var && !a.value.p_byte.is_null() {
                    ptr::read_unaligned(a.value.p_byte)
                } else {
                    a.value.byte_val
                };
                DynamicArgValue::Int(v as i64)
            }
            SDT_SHORT => {
                let v = if is_var && !a.value.p_short.is_null() {
                    ptr::read_unaligned(a.value.p_short)
                } else {
                    a.value.short_val
                };
                DynamicArgValue::Int(v as i64)
            }
            SDT_UINT16 => {
                let v = if is_var && !a.value.p_uint16.is_null() {
                    ptr::read_unaligned(a.value.p_uint16)
                } else {
                    a.value.uint16_val
                };
                DynamicArgValue::UInt(v as u64)
            }
            SDT_INT => {
                let v = if is_var && !a.value.p_int.is_null() {
                    ptr::read_unaligned(a.value.p_int)
                } else {
                    a.value.int_val
                };
                DynamicArgValue::Int(v as i64)
            }
            SDT_UINT32 => {
                let v = if is_var && !a.value.p_uint.is_null() {
                    ptr::read_unaligned(a.value.p_uint)
                } else {
                    a.value.uint_val
                };
                DynamicArgValue::UInt(v as u64)
            }
            SDT_INT64 => {
                let v = if is_var && !a.value.p_int64.is_null() {
                    ptr::read_unaligned(a.value.p_int64)
                } else {
                    a.value.int64_val
                };
                DynamicArgValue::Int(v)
            }
            SDT_UINT64 => {
                let v = if is_var && !a.value.p_uint64.is_null() {
                    ptr::read_unaligned(a.value.p_uint64)
                } else {
                    a.value.uint64_val
                };
                DynamicArgValue::UInt(v)
            }
            SDT_INT_PTR => {
                let v = if is_var && !a.value.p_intptr.is_null() {
                    ptr::read_unaligned(a.value.p_intptr)
                } else {
                    a.value.intptr_val
                };
                DynamicArgValue::Int(v as i64)
            }
            SDT_PTR => {
                let v = if is_var && !a.value.p_uintptr.is_null() {
                    ptr::read_unaligned(a.value.p_uintptr)
                } else {
                    a.value.uintptr_val
                };
                DynamicArgValue::UInt(v as u64)
            }
            SDT_FLOAT => {
                let v = if is_var && !a.value.p_float.is_null() {
                    ptr::read_unaligned(a.value.p_float)
                } else {
                    a.value.float_val
                };
                DynamicArgValue::Float(v as f64)
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var && !a.value.p_double.is_null() {
                    ptr::read_unaligned(a.value.p_double)
                } else {
                    a.value.double_val
                };
                DynamicArgValue::Float(v)
            }
            SDT_BIN => {
                let bp = if is_var {
                    if a.value.pp_bin.is_null() {
                        ptr::null()
                    } else {
                        ptr::read_unaligned(a.value.pp_bin) as *const u8
                    }
                } else {
                    a.value.bin_ptr as *const u8
                };
                DynamicArgValue::Bytes(edk::marshal::bin_to_slice(bp).to_vec())
            }
            _ => DynamicArgValue::Null,
        }
    }
}

#[allow(dead_code)]
fn _keep_mdata_value_import() {
    let _ = MDataValue::zeroed();
}
