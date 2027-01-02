//! 结构体内存读写与宿主数组分配/释放工具（对齐 `easycl` 紧缩布局）。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::{reflect_type, Bool};
use edk::reflect::StructDescRef;

use crate::value::{SqlRowData, SqlValue};

use super::schema::{ColumnSchema, EntitySchema};

/// 读取结构体中单个标量/文本/字节集字段的值。
///
/// # Safety
/// `base` 必须指向符合 `ReflectStructDesc` 布局的有效结构体内存。
pub(super) unsafe fn read_field_value(base: *const u8, col: &ColumnSchema) -> SqlValue {
    let fp = base.add(col.offset);
    match col.type_kind {
        reflect_type::BYTE => {
            let v = if col.elem_size == 1 {
                *fp
            } else {
                (ptr::read_unaligned(fp as *const u32) & 0xFF) as u8
            };
            SqlValue::Int(v as i64)
        }
        reflect_type::SHORT => {
            let v = if col.elem_size == 2 {
                ptr::read_unaligned(fp as *const i16)
            } else {
                ptr::read_unaligned(fp as *const i32) as i16
            };
            SqlValue::Int(v as i64)
        }
        reflect_type::UINT16 => {
            let v = if col.elem_size == 2 {
                ptr::read_unaligned(fp as *const u16)
            } else {
                (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16
            };
            SqlValue::UInt(v as u64)
        }
        reflect_type::INT => SqlValue::Int(ptr::read_unaligned(fp as *const i32) as i64),
        reflect_type::UINT32 => SqlValue::UInt(ptr::read_unaligned(fp as *const u32) as u64),
        reflect_type::INT64 => SqlValue::Int(ptr::read_unaligned(fp as *const i64)),
        reflect_type::UINT64 => SqlValue::UInt(ptr::read_unaligned(fp as *const u64)),
        reflect_type::INT_PTR => SqlValue::Int(ptr::read_unaligned(fp as *const isize) as i64),
        reflect_type::UINT_PTR => SqlValue::UInt(ptr::read_unaligned(fp as *const usize) as u64),
        reflect_type::FLOAT => SqlValue::Float(ptr::read_unaligned(fp as *const f32) as f64),
        reflect_type::DOUBLE | reflect_type::DATE_TIME => {
            SqlValue::Float(ptr::read_unaligned(fp as *const f64))
        }
        reflect_type::BOOL => SqlValue::Bool(ptr::read_unaligned(fp as *const Bool) != 0),
        reflect_type::TEXT => {
            let tp = ptr::read_unaligned(fp as *const *const c_char);
            if tp.is_null() {
                SqlValue::Text(String::new())
            } else {
                SqlValue::Text(CStr::from_ptr(tp).to_string_lossy().into_owned())
            }
        }
        reflect_type::BIN => {
            let bp = ptr::read_unaligned(fp as *const *const u8);
            let slice = edk::marshal::bin_to_slice(bp);
            SqlValue::Bytes(slice.to_vec())
        }
        reflect_type::JSON => {
            let box_ptr = ptr::read_unaligned(fp as *const *const c_void);
            if !box_ptr.is_null() {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    let h = ptr::read_unaligned(box_ptr as *const *const edk::abi::JsonHandle);
                    if !h.is_null() {
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(
                            data: *const c_char,
                            len: usize,
                            user: *mut c_void,
                        ) {
                            let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(
                                || unsafe {
                                    if !data.is_null() && !user.is_null() && len > 0 {
                                        let out = &mut *(user as *mut Vec<u8>);
                                        out.extend_from_slice(core::slice::from_raw_parts(
                                            data as *const u8,
                                            len,
                                        ));
                                    }
                                },
                            ));
                        }
                        (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                        return SqlValue::Text(String::from_utf8_lossy(&buf).into_owned());
                    }
                }
            }
            SqlValue::Null
        }
        _ => SqlValue::Null,
    }
}

/// 将 `SqlValue` 写入结构体对应字段（自动释放旧文本/字节集宿主内存，避免泄漏）。
///
/// # Safety
/// `base` 必须指向符合 `ReflectStructDesc` 布局的可写结构体内存。
pub(super) unsafe fn write_field_value(base: *mut u8, col: &ColumnSchema, val: &SqlValue) {
    let fp = base.add(col.offset);
    if matches!(val, SqlValue::Null) {
        match col.type_kind {
            reflect_type::BYTE => {
                if col.elem_size == 1 {
                    *fp = 0;
                } else {
                    ptr::write_unaligned(fp as *mut u32, 0);
                }
            }
            reflect_type::SHORT => {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut i16, 0);
                } else {
                    ptr::write_unaligned(fp as *mut i32, 0);
                }
            }
            reflect_type::UINT16 => {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut u16, 0);
                } else {
                    ptr::write_unaligned(fp as *mut u32, 0);
                }
            }
            reflect_type::INT | reflect_type::UINT32 | reflect_type::BOOL => {
                ptr::write_unaligned(fp as *mut i32, 0);
            }
            reflect_type::INT64 | reflect_type::UINT64 => {
                ptr::write_unaligned(fp as *mut i64, 0);
            }
            reflect_type::INT_PTR | reflect_type::UINT_PTR => {
                ptr::write_unaligned(fp as *mut usize, 0);
            }
            reflect_type::FLOAT => ptr::write_unaligned(fp as *mut f32, 0.0),
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                ptr::write_unaligned(fp as *mut f64, 0.0);
            }
            reflect_type::TEXT | reflect_type::BIN => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
            }
            _ => {}
        }
        return;
    }

    match col.type_kind {
        reflect_type::BYTE => {
            if let Some(v) = val.as_i64() {
                if col.elem_size == 1 {
                    *fp = v as u8;
                } else {
                    ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                }
            }
        }
        reflect_type::SHORT => {
            if let Some(v) = val.as_i64() {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut i16, v as i16);
                } else {
                    ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                }
            }
        }
        reflect_type::UINT16 => {
            if let Some(v) = val.as_u64() {
                if col.elem_size == 2 {
                    ptr::write_unaligned(fp as *mut u16, v as u16);
                } else {
                    ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                }
            }
        }
        reflect_type::INT => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut i32, v as i32);
            }
        }
        reflect_type::UINT32 => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut u32, v as u32);
            }
        }
        reflect_type::INT64 => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut i64, v);
            }
        }
        reflect_type::UINT64 => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut u64, v);
            }
        }
        reflect_type::INT_PTR => {
            if let Some(v) = val.as_i64() {
                ptr::write_unaligned(fp as *mut isize, v as isize);
            }
        }
        reflect_type::UINT_PTR => {
            if let Some(v) = val.as_u64() {
                ptr::write_unaligned(fp as *mut usize, v as usize);
            }
        }
        reflect_type::FLOAT => {
            if let Some(v) = val.as_f64() {
                ptr::write_unaligned(fp as *mut f32, v as f32);
            }
        }
        reflect_type::DOUBLE | reflect_type::DATE_TIME => {
            if let Some(v) = val.as_f64() {
                ptr::write_unaligned(fp as *mut f64, v);
            }
        }
        reflect_type::BOOL => {
            if let Some(v) = val.as_bool() {
                ptr::write_unaligned(fp as *mut Bool, if v { 1 } else { 0 });
            }
        }
        reflect_type::TEXT => {
            let old = ptr::read_unaligned(fp as *const *mut c_void);
            if !old.is_null() {
                edk::host::free(old);
            }
            let s = val.as_text().unwrap_or_default();
            let new_p = edk::host::clone_text(&s);
            ptr::write_unaligned(fp as *mut *mut c_char, new_p);
        }
        reflect_type::BIN => {
            let old = ptr::read_unaligned(fp as *const *mut c_void);
            if !old.is_null() {
                edk::host::free(old);
            }
            let bytes = val.as_bytes().unwrap_or_default();
            let new_p = if bytes.is_empty() {
                ptr::null_mut()
            } else {
                edk::host::clone_bin(&bytes)
            };
            ptr::write_unaligned(fp as *mut *mut u8, new_p);
        }
        reflect_type::JSON => {
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                let mut box_ptr = ptr::read_unaligned(fp as *const *mut *mut edk::abi::JsonHandle);
                if box_ptr.is_null() {
                    box_ptr = edk::host::alloc(size_of::<*mut edk::abi::JsonHandle>())
                        as *mut *mut edk::abi::JsonHandle;
                    if !box_ptr.is_null() {
                        *box_ptr = ptr::null_mut();
                        ptr::write_unaligned(fp as *mut *mut *mut edk::abi::JsonHandle, box_ptr);
                    }
                }
                if !box_ptr.is_null() {
                    let s = val.as_text().unwrap_or_else(|| "null".to_string());
                    let _ = (jvt.parse)(
                        box_ptr,
                        s.as_ptr() as *const c_char,
                        s.len(),
                        None,
                        ptr::null_mut(),
                    );
                }
            }
        }
        _ => {}
    }
}

/// 将单行查询结果填充到目标结构体内存。
pub(super) unsafe fn populate_struct_from_row(base: *mut u8, entity: &EntitySchema, row: &SqlRowData) {
    for col in &entity.columns {
        if !col.is_mapped() {
            continue;
        }
        let candidates = [
            col.col_name.as_str(),
            col.field_name.as_str(),
            col.json_name.as_str(),
        ];
        if let Some(val) = row.find_column(&candidates) {
            write_field_value(base, col, val);
        }
    }
}

/// 分配单个结构体实例并写入 `slot`。
pub(super) unsafe fn alloc_struct_instance(desc: StructDescRef<'_>, slot: *mut *mut c_void) -> *mut c_void {
    if let Some(new_fn) = desc.new_fn() {
        new_fn(slot);
        return ptr::read_unaligned(slot);
    }
    let sz = (desc.byte_size() as usize).max(4);
    let mem = edk::host::alloc(sz);
    if !mem.is_null() {
        ptr::write_bytes(mem as *mut u8, 0, sz);
    }
    ptr::write_unaligned(slot, mem);
    mem
}

/// 释放已有的一维/多维结构体数组变量（逐个调用 `desc.release_fn()` 或宿主释放）。
pub(super) unsafe fn release_struct_array(desc: StructDescRef<'_>, arr_ptr: *mut u8) {
    if arr_ptr.is_null() {
        return;
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if (1..=16).contains(&dims) {
        let mut total = 1usize;
        for d in 0..(dims as usize) {
            let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
            if bound <= 0 {
                total = 0;
                break;
            }
            total = total.saturating_mul(bound as usize);
        }
        let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
        let stride = size_of::<*mut c_void>();
        for i in 0..total {
            let eslot = elem_base.add(i * stride) as *mut *mut c_void;
            if let Some(rel) = desc.release_fn() {
                rel(eslot);
            } else {
                let p = ptr::read_unaligned(eslot);
                if !p.is_null() {
                    edk::host::free(p);
                    ptr::write_unaligned(eslot, ptr::null_mut());
                }
            }
        }
    }
    edk::host::free(arr_ptr as *mut c_void);
}
