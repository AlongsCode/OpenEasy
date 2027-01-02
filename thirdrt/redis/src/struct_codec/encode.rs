//! 结构体与结构体数组 -> `serde_json::Value` 序列化实现。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::{reflect_field_flag, reflect_type, Bool};
use edk::reflect::{FieldDescRef, StructArgRef, StructDescRef};
use serde_json::{Map, Value};

use super::{
    base64_encode, elem_byte_size, f64_to_json, is_value_empty, json_handle_to_value,
    MAX_STRUCT_DEPTH,
};

/// 将 `StructArgRef` 序列化为紧凑 JSON 文本（支持单个结构体与结构体数组）。
pub unsafe fn struct_arg_to_json_string(arg: StructArgRef<'_>) -> Result<String, String> {
    let val = if arg.is_array() {
        struct_array_to_value(arg.desc(), arg.data_ptr() as *const u8, 0)?
    } else {
        struct_to_value_inner(arg.desc(), arg.data_ptr() as *const c_void, 0)?
    };
    serde_json::to_string(&val).map_err(|e| format!("结构体 JSON 序列化失败: {e}"))
}

unsafe fn struct_array_to_value(
    desc: StructDescRef<'_>,
    arr_ptr: *const u8,
    depth: usize,
) -> Result<Value, String> {
    if arr_ptr.is_null() {
        return Ok(Value::Array(Vec::new()));
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        return Ok(Value::Array(Vec::new()));
    }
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
    let stride = size_of::<*const c_void>();
    let mut items = Vec::with_capacity(total);
    for i in 0..total {
        let child_ptr = ptr::read_unaligned(elem_base.add(i * stride) as *const *const c_void);
        if child_ptr.is_null() {
            items.push(Value::Null);
        } else {
            items.push(struct_to_value_inner(desc, child_ptr, depth + 1)?);
        }
    }
    Ok(Value::Array(items))
}

unsafe fn array_field_to_value(
    f: FieldDescRef<'_>,
    arr_ptr: *const u8,
    omit_empty: bool,
    depth: usize,
) -> Result<Option<Value>, String> {
    if arr_ptr.is_null() {
        return Ok(if omit_empty {
            None
        } else {
            Some(Value::Array(Vec::new()))
        });
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        return Ok(if omit_empty {
            None
        } else {
            Some(Value::Array(Vec::new()))
        });
    }
    let mut total = 1usize;
    for d in 0..(dims as usize) {
        let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
        if bound <= 0 {
            total = 0;
            break;
        }
        total = total.saturating_mul(bound as usize);
    }
    if total == 0 && omit_empty {
        return Ok(None);
    }
    let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
    let stride = elem_byte_size(f);
    let mut arr = Vec::with_capacity(total);

    for i in 0..total {
        let ep = elem_base.add(i * stride);
        let item = match f.type_kind() {
            reflect_type::BYTE => Value::Number((*ep as i64).into()),
            reflect_type::SHORT => {
                Value::Number((ptr::read_unaligned(ep as *const i16) as i64).into())
            }
            reflect_type::UINT16 => {
                Value::Number((ptr::read_unaligned(ep as *const u16) as u64).into())
            }
            reflect_type::INT => {
                Value::Number((ptr::read_unaligned(ep as *const i32) as i64).into())
            }
            reflect_type::UINT32 => {
                Value::Number((ptr::read_unaligned(ep as *const u32) as u64).into())
            }
            reflect_type::INT64 => Value::Number(ptr::read_unaligned(ep as *const i64).into()),
            reflect_type::UINT64 => Value::Number(ptr::read_unaligned(ep as *const u64).into()),
            reflect_type::INT_PTR => {
                Value::Number((ptr::read_unaligned(ep as *const isize) as i64).into())
            }
            reflect_type::UINT_PTR => {
                Value::Number((ptr::read_unaligned(ep as *const usize) as u64).into())
            }
            reflect_type::FLOAT => f64_to_json(ptr::read_unaligned(ep as *const f32) as f64),
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                f64_to_json(ptr::read_unaligned(ep as *const f64))
            }
            reflect_type::BOOL => Value::Bool(ptr::read_unaligned(ep as *const Bool) != 0),
            reflect_type::TEXT => {
                let tp = ptr::read_unaligned(ep as *const *const c_char);
                let s = if tp.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(tp).to_string_lossy().into_owned()
                };
                Value::String(s)
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(ep as *const *const u8);
                let slice = edk::marshal::bin_to_slice(bp);
                Value::String(base64_encode(slice))
            }
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(ep as *const *const c_void);
                json_handle_to_value(box_ptr)
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(ep as *const *const c_void);
                if child_ptr.is_null() {
                    Value::Null
                } else if let Some(sub) = f.sub_desc() {
                    struct_to_value_inner(sub, child_ptr, depth + 1)?
                } else {
                    Value::Null
                }
            }
            _ => Value::Null,
        };
        arr.push(item);
    }

    Ok(Some(Value::Array(arr)))
}

unsafe fn struct_to_value_inner(
    desc: StructDescRef<'_>,
    struct_ptr: *const c_void,
    depth: usize,
) -> Result<Value, String> {
    if depth > MAX_STRUCT_DEPTH {
        return Err("结构体序列化嵌套层数超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Ok(Value::Null);
    }
    let base = struct_ptr as *const u8;
    let mut map = Map::with_capacity(desc.field_count());

    for f in desc.fields() {
        if (f.flags() & reflect_field_flag::IGNORE_JSON) != 0 {
            continue;
        }
        let key = f.json_name();
        if key.is_empty() {
            continue;
        }
        let omit_empty = (f.flags() & reflect_field_flag::OMIT_EMPTY) != 0;
        let fp = base.add(f.offset());

        if f.is_array() {
            let arr_ptr = ptr::read_unaligned(fp as *const *const u8);
            if let Some(arr_val) = array_field_to_value(f, arr_ptr, omit_empty, depth)? {
                map.insert(key.to_string(), arr_val);
            }
            continue;
        }

        let val_opt: Option<Value> = match f.type_kind() {
            reflect_type::BYTE => {
                // On little-endian, low byte matches both 1B raw and 4B promoted easycl slots
                let v = *fp;
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::SHORT => {
                let v = if f.elem_size() == 2 {
                    ptr::read_unaligned(fp as *const i16)
                } else {
                    ptr::read_unaligned(fp as *const i32) as i16
                };
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT16 => {
                let v = if f.elem_size() == 2 {
                    ptr::read_unaligned(fp as *const u16)
                } else {
                    (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16
                };
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::INT => {
                let v = ptr::read_unaligned(fp as *const i32);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT32 => {
                let v = ptr::read_unaligned(fp as *const u32);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::INT64 => {
                let v = ptr::read_unaligned(fp as *const i64);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number(v.into()))
                }
            }
            reflect_type::UINT64 => {
                let v = ptr::read_unaligned(fp as *const u64);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number(v.into()))
                }
            }
            reflect_type::INT_PTR => {
                let v = ptr::read_unaligned(fp as *const isize);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT_PTR => {
                let v = ptr::read_unaligned(fp as *const usize);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::FLOAT => {
                let v = ptr::read_unaligned(fp as *const f32);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    Some(f64_to_json(v as f64))
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                let v = ptr::read_unaligned(fp as *const f64);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    Some(f64_to_json(v))
                }
            }
            reflect_type::BOOL => {
                let v = ptr::read_unaligned(fp as *const Bool) != 0;
                if omit_empty && !v {
                    None
                } else {
                    Some(Value::Bool(v))
                }
            }
            reflect_type::TEXT => {
                let tp = ptr::read_unaligned(fp as *const *const c_char);
                let s = if tp.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(tp).to_string_lossy().into_owned()
                };
                if omit_empty && s.is_empty() {
                    None
                } else {
                    Some(Value::String(s))
                }
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(fp as *const *const u8);
                let slice = edk::marshal::bin_to_slice(bp);
                if omit_empty && slice.is_empty() {
                    None
                } else {
                    Some(Value::String(base64_encode(slice)))
                }
            }
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(fp as *const *const c_void);
                let jv = json_handle_to_value(box_ptr);
                if omit_empty && is_value_empty(&jv) {
                    None
                } else {
                    Some(jv)
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(fp as *const *const c_void);
                if child_ptr.is_null() {
                    if omit_empty {
                        None
                    } else {
                        Some(Value::Null)
                    }
                } else if let Some(sub) = f.sub_desc() {
                    let cv = struct_to_value_inner(sub, child_ptr, depth + 1)?;
                    if omit_empty && is_value_empty(&cv) {
                        None
                    } else {
                        Some(cv)
                    }
                } else {
                    None
                }
            }
            _ => None,
        };

        if let Some(v) = val_opt {
            map.insert(key.to_string(), v);
        }
    }

    Ok(Value::Object(map))
}
