//! `MDataInf` 与 `serde_json::Value` / 原始字节之间的转换以及堆所有权释放。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;

use edk::abi::*;
use serde_json::{json, Value};

pub fn mdata_to_json_value(val: *const MDataInf) -> Value {
    if val.is_null() {
        return Value::Null;
    }
    let slot = unsafe { ptr::read_unaligned(val) };
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => Value::Null,
            SDT_BOOL => {
                let b = if is_var && !slot.value.p_bool.is_null() {
                    *slot.value.p_bool != 0
                } else {
                    slot.value.bool_val != 0
                };
                Value::Bool(b)
            }
            SDT_BYTE => {
                let v = if is_var && !slot.value.p_byte.is_null() {
                    *slot.value.p_byte
                } else {
                    slot.value.byte_val
                };
                json!(v)
            }
            SDT_SHORT => {
                let v = if is_var && !slot.value.p_short.is_null() {
                    *slot.value.p_short
                } else {
                    slot.value.short_val
                };
                json!(v)
            }
            SDT_UINT16 => {
                let v = if is_var && !slot.value.p_uint16.is_null() {
                    *slot.value.p_uint16
                } else {
                    slot.value.uint16_val
                };
                json!(v)
            }
            SDT_INT => {
                let v = if is_var && !slot.value.p_int.is_null() {
                    *slot.value.p_int
                } else {
                    slot.value.int_val
                };
                json!(v)
            }
            SDT_UINT32 => {
                let v = if is_var && !slot.value.p_uint.is_null() {
                    *slot.value.p_uint
                } else {
                    slot.value.uint_val
                };
                json!(v)
            }
            SDT_INT64 => {
                let v = if is_var && !slot.value.p_int64.is_null() {
                    *slot.value.p_int64
                } else {
                    slot.value.int64_val
                };
                json!(v)
            }
            SDT_UINT64 => {
                let v = if is_var && !slot.value.p_uint64.is_null() {
                    *slot.value.p_uint64
                } else {
                    slot.value.uint64_val
                };
                json!(v)
            }
            SDT_INT_PTR => {
                let v = if is_var && !slot.value.p_intptr.is_null() {
                    *slot.value.p_intptr
                } else {
                    slot.value.intptr_val
                };
                json!(v as i64)
            }
            SDT_FLOAT => {
                let v = if is_var && !slot.value.p_float.is_null() {
                    *slot.value.p_float
                } else {
                    slot.value.float_val
                };
                json!(v)
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var && !slot.value.p_double.is_null() {
                    *slot.value.p_double
                } else {
                    slot.value.double_val
                };
                json!(v)
            }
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
                if p.is_null() {
                    Value::String(String::new())
                } else {
                    Value::String(CStr::from_ptr(p).to_string_lossy().into_owned())
                }
            }
            SDT_BIN => {
                let bytes = mdata_extract_bin(&slot, is_var);
                Value::String(String::from_utf8_lossy(&bytes).into_owned())
            }
            JSON_DATA_TYPE => {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    let h = if is_var
                        && !slot.value.pp_compound_data.is_null()
                        && !(*slot.value.pp_compound_data).is_null()
                    {
                        (*((*slot.value.pp_compound_data) as *const JsonBox)).handle
                    } else if !slot.value.compound_data.is_null() {
                        (*(slot.value.compound_data as *const JsonBox)).handle
                    } else {
                        ptr::null_mut()
                    };
                    if !h.is_null() {
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(
                            data: *const c_char,
                            len: usize,
                            user: *mut c_void,
                        ) {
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
                        (jvt.stringify)(
                            h,
                            0,
                            Some(sink),
                            &mut buf as *mut Vec<u8> as *mut c_void,
                        );
                        if let Ok(v) = serde_json::from_slice::<Value>(&buf) {
                            return v;
                        }
                    }
                }
                Value::Null
            }
            _ => Value::Null,
        }
    }
}

unsafe fn mdata_extract_bin(slot: &MDataInf, is_var: bool) -> Vec<u8> {
    let p = if is_var {
        if slot.value.pp_bin.is_null() {
            ptr::null()
        } else {
            *slot.value.pp_bin as *const u8
        }
    } else {
        slot.value.bin_ptr as *const u8
    };
    if p.is_null() {
        return Vec::new();
    }
    let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
    if len <= 0 {
        return Vec::new();
    }
    slice::from_raw_parts(p.add(8), len as usize).to_vec()
}

pub(super) fn mdata_to_raw_bytes(val: *const MDataInf) -> Option<Vec<u8>> {
    if val.is_null() {
        return None;
    }
    let slot = unsafe { ptr::read_unaligned(val) };
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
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
                if p.is_null() {
                    Some(Vec::new())
                } else {
                    Some(CStr::from_ptr(p).to_bytes().to_vec())
                }
            }
            SDT_BIN => Some(mdata_extract_bin(&slot, is_var)),
            _ => {
                let jv = mdata_to_json_value(val);
                Some(jv.to_string().into_bytes())
            }
        }
    }
}

pub(super) unsafe fn free_owned_mdata(slot: &MDataInf) {
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    match base {
        SDT_TEXT => {
            if !slot.value.text_ptr.is_null() {
                edk::host::free(slot.value.text_ptr as *mut c_void);
            }
        }
        SDT_BIN => {
            if !slot.value.bin_ptr.is_null() {
                edk::host::free(slot.value.bin_ptr as *mut c_void);
            }
        }
        JSON_DATA_TYPE => {
            let jb = slot.value.compound_data as *mut JsonBox;
            if !jb.is_null() {
                if !(*jb).handle.is_null() {
                    if let Some(jvt) = edk::host::json_vtable().as_ref() {
                        (jvt.release)((*jb).handle);
                    }
                }
                edk::host::free(jb as *mut c_void);
            }
        }
        _ => {}
    }
}
