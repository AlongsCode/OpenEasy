//! JSON 命令参数读取、易语言任意值到 `NodePtr` 转换与返回值写回辅助函数。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;

use edk::abi::*;

use crate::runtime::json::{add_ref, as_handle_const, as_node, as_node_const, JsonNode, NodePtr};
use crate::runtime::{datetime, value};

use super::JSON_LOCAL_DT;

#[inline]
pub(crate) unsafe fn extract_slot(arg: &MDataInf) -> *mut *mut JsonHandle {
    let slot = value::copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    box_ptr as *mut *mut JsonHandle
}

#[inline]
pub(crate) unsafe fn extract_handle(arg: &MDataInf) -> *const JsonHandle {
    let slot = value::copy_slot(arg);
    let box_ptr = if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
        *slot.value.pp_compound_data
    } else {
        slot.value.compound_data
    };
    if box_ptr.is_null() {
        ptr::null()
    } else {
        *(box_ptr as *const *const JsonHandle)
    }
}

pub(crate) unsafe fn arg_text_owned(arg: &MDataInf) -> String {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_TEXT {
        return String::new();
    }
    let s = if (slot.dt_data_type & DT_IS_VAR) != 0 {
        if slot.value.pp_text.is_null() {
            ptr::null()
        } else {
            *slot.value.pp_text
        }
    } else {
        slot.value.text_ptr
    };
    if s.is_null() {
        String::new()
    } else {
        CStr::from_ptr(s).to_string_lossy().into_owned()
    }
}

pub(crate) unsafe fn arg_int(arg: &MDataInf, def: i32) -> i32 {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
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
        SDT_INT64 => {
            (if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            }) as i32
        }
        SDT_SHORT => {
            (if is_var && !slot.value.p_short.is_null() {
                *slot.value.p_short
            } else {
                slot.value.short_val
            }) as i32
        }
        SDT_BYTE => {
            (if is_var && !slot.value.p_byte.is_null() {
                *slot.value.p_byte
            } else {
                slot.value.byte_val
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
        _ => def,
    }
}

pub(crate) unsafe fn arg_i64(arg: &MDataInf, def: i64) -> i64 {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    match base {
        SDT_INT64 => {
            if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            }
        }
        SDT_INT => {
            (if is_var && !slot.value.p_int.is_null() {
                *slot.value.p_int
            } else {
                slot.value.int_val
            }) as i64
        }
        SDT_UINT32 => {
            (if is_var && !slot.value.p_uint.is_null() {
                *slot.value.p_uint
            } else {
                slot.value.uint_val
            }) as i64
        }
        SDT_UINT64 => {
            (if is_var && !slot.value.p_uint64.is_null() {
                *slot.value.p_uint64
            } else {
                slot.value.uint64_val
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
        SDT_SHORT => {
            (if is_var && !slot.value.p_short.is_null() {
                *slot.value.p_short
            } else {
                slot.value.short_val
            }) as i64
        }
        SDT_BYTE => {
            (if is_var && !slot.value.p_byte.is_null() {
                *slot.value.p_byte
            } else {
                slot.value.byte_val
            }) as i64
        }
        _ => def,
    }
}

pub(crate) unsafe fn arg_double(arg: &MDataInf, def: f64) -> f64 {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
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
        SDT_INT => {
            (if is_var && !slot.value.p_int.is_null() {
                *slot.value.p_int
            } else {
                slot.value.int_val
            }) as f64
        }
        SDT_INT64 => {
            (if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            }) as f64
        }
        SDT_INT_PTR => {
            (if is_var && !slot.value.p_intptr.is_null() {
                *slot.value.p_intptr
            } else {
                slot.value.intptr_val
            }) as f64
        }
        SDT_PTR => {
            (if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            }) as f64
        }
        _ => def,
    }
}

pub(crate) unsafe fn arg_bool(arg: &MDataInf, def: bool) -> bool {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    if base == SDT_BOOL {
        let v = if is_var && !slot.value.p_bool.is_null() {
            *slot.value.p_bool
        } else {
            slot.value.bool_val
        };
        v != 0
    } else {
        def
    }
}

pub(crate) unsafe fn arg_raw_ptr(arg: &MDataInf) -> *mut c_void {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let raw: usize = match base {
        SDT_PTR => {
            if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            }
        }
        SDT_INT_PTR => {
            (if is_var && !slot.value.p_intptr.is_null() {
                *slot.value.p_intptr
            } else {
                slot.value.intptr_val
            }) as usize
        }
        SDT_UINT64 => {
            (if is_var && !slot.value.p_uint64.is_null() {
                *slot.value.p_uint64
            } else {
                slot.value.uint64_val
            }) as usize
        }
        SDT_INT64 => {
            (if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            }) as usize
        }
        SDT_UINT32 => {
            (if is_var && !slot.value.p_uint.is_null() {
                *slot.value.p_uint
            } else {
                slot.value.uint_val
            }) as usize
        }
        SDT_INT => {
            (if is_var && !slot.value.p_int.is_null() {
                *slot.value.p_int
            } else {
                slot.value.int_val
            }) as usize
        }
        _ => 0,
    };
    raw as *mut c_void
}

pub(crate) unsafe fn arg_bin_slice<'a>(arg: &MDataInf) -> &'a [u8] {
    let slot = value::copy_slot(arg);
    let base = slot.dt_data_type & !DT_IS_VAR;
    if base != SDT_BIN {
        return &[];
    }
    let raw = if (slot.dt_data_type & DT_IS_VAR) != 0 {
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

/// 将任意易语言 `MDataInf`（标量、文本、字节集、嵌套 JSON 或一维/多维数组）转换为 `NodePtr`。
pub(crate) unsafe fn node_from_mdata(arg: &MDataInf) -> NodePtr {
    let slot = value::copy_slot(arg);
    let is_ary = (slot.dt_data_type & DT_IS_ARY) != 0;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let dt = slot.dt_data_type & !(DT_IS_ARY | DT_IS_VAR);

    // 1. 易语言数组参数（`AS_RECEIVE_ALL_TYPE`）
    if is_ary && !slot.value.ary_data.is_null() {
        let raw = slot.value.ary_data as *const u8;
        let dims = ptr::read_unaligned(raw as *const i32);
        if (1..=16).contains(&dims) {
            let mut total = 1usize;
            for d in 0..(dims as usize) {
                let n = ptr::read_unaligned(raw.add(4 + d * 4) as *const i32);
                if n <= 0 {
                    total = 0;
                    break;
                }
                total = total.saturating_mul(n as usize);
            }
            let elem_base = raw.add(4 + (dims as usize) * 4);
            let mut arr = Box::new(JsonNode::new_null());
            arr.kind = JsonKind::ARRAY;
            arr.arr_val.reserve(total);
            for i in 0..total {
                if dt == JSON_DATA_TYPE || dt == JSON_LOCAL_DT {
                    let box_ptr = ptr::read_unaligned(
                        elem_base.add(i * size_of::<*mut c_void>()) as *const *const c_void,
                    );
                    let ch = if box_ptr.is_null() {
                        ptr::null()
                    } else {
                        *(box_ptr as *const *const JsonHandle)
                    };
                    if !ch.is_null() {
                        arr.arr_val.push(NodePtr::from_borrowed(as_node_const(ch)));
                    } else {
                        arr.arr_val.push(NodePtr::new_null());
                    }
                    continue;
                }
                let mut item = Box::new(JsonNode::new_null());
                match dt {
                    SDT_BYTE => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = *elem_base.add(i) as i64;
                    }
                    SDT_SHORT => {
                        let v = ptr::read_unaligned(elem_base.add(i * 2) as *const i16);
                        item.kind = JsonKind::INT64;
                        item.i64_val = v as i64;
                    }
                    SDT_UINT16 => {
                        let v = ptr::read_unaligned(elem_base.add(i * 2) as *const u16);
                        item.kind = JsonKind::UINT64;
                        item.u64_val = v as u64;
                    }
                    SDT_INT => {
                        let v = ptr::read_unaligned(elem_base.add(i * 4) as *const i32);
                        item.kind = JsonKind::INT64;
                        item.i64_val = v as i64;
                    }
                    SDT_UINT32 => {
                        let v = ptr::read_unaligned(elem_base.add(i * 4) as *const u32);
                        item.kind = JsonKind::UINT64;
                        item.u64_val = v as u64;
                    }
                    SDT_INT64 => {
                        let v = ptr::read_unaligned(elem_base.add(i * 8) as *const i64);
                        item.kind = JsonKind::INT64;
                        item.i64_val = v;
                    }
                    SDT_UINT64 => {
                        let v = ptr::read_unaligned(elem_base.add(i * 8) as *const u64);
                        item.kind = JsonKind::UINT64;
                        item.u64_val = v;
                    }
                    SDT_INT_PTR => {
                        let v = ptr::read_unaligned(
                            elem_base.add(i * size_of::<isize>()) as *const isize,
                        );
                        item.kind = JsonKind::INT64;
                        item.i64_val = v as i64;
                    }
                    SDT_PTR => {
                        let v = ptr::read_unaligned(
                            elem_base.add(i * size_of::<usize>()) as *const usize,
                        );
                        item.kind = JsonKind::UINT64;
                        item.u64_val = v as u64;
                    }
                    SDT_FLOAT => {
                        let v = ptr::read_unaligned(elem_base.add(i * 4) as *const f32);
                        item.kind = JsonKind::DOUBLE;
                        item.dbl_val = v as f64;
                    }
                    SDT_DOUBLE => {
                        let v = ptr::read_unaligned(elem_base.add(i * 8) as *const f64);
                        item.kind = JsonKind::DOUBLE;
                        item.dbl_val = v;
                    }
                    SDT_BOOL => {
                        let v = ptr::read_unaligned(elem_base.add(i * 4) as *const Bool);
                        item.kind = JsonKind::BOOL;
                        item.bool_val = v != 0;
                    }
                    SDT_DATE_TIME => {
                        let v = ptr::read_unaligned(elem_base.add(i * 8) as *const f64);
                        item.kind = JsonKind::STRING;
                        item.str_val = datetime::format_datetime_utf8(v, 1);
                    }
                    SDT_TEXT => {
                        let p = ptr::read_unaligned(
                            elem_base.add(i * size_of::<*const c_char>()) as *const *const c_char,
                        );
                        item.kind = JsonKind::STRING;
                        if !p.is_null() {
                            item.str_val = CStr::from_ptr(p).to_string_lossy().into_owned();
                        }
                    }
                    SDT_BIN => {
                        let p = ptr::read_unaligned(
                            elem_base.add(i * size_of::<*const Byte>()) as *const *const Byte,
                        );
                        item.kind = JsonKind::BYTES;
                        let sp = edk::marshal::bin_to_slice(p);
                        if !sp.is_empty() {
                            item.bin_val.extend_from_slice(sp);
                        }
                    }
                    _ => {}
                }
                arr.arr_val.push(NodePtr::from_owned(Box::into_raw(item)));
            }
            return NodePtr::from_owned(Box::into_raw(arr));
        }
    }

    // 2. 嵌套 JSON 对象（O(1) COW 引用计数保留）
    if dt == JSON_DATA_TYPE || dt == JSON_LOCAL_DT {
        let h = extract_handle(&slot);
        if h.is_null() {
            return NodePtr::new_null();
        }
        return NodePtr::from_borrowed(as_node_const(h));
    }

    // 3. 基础标量 / 文本 / 字节集 / 日期时间
    let mut n = Box::new(JsonNode::new_null());
    match dt {
        SDT_NULL => n.kind = JsonKind::NULL,
        SDT_BOOL => {
            n.kind = JsonKind::BOOL;
            let v = if is_var && !slot.value.p_bool.is_null() {
                *slot.value.p_bool
            } else {
                slot.value.bool_val
            };
            n.bool_val = v != 0;
        }
        SDT_BYTE => {
            n.kind = JsonKind::INT64;
            let v = if is_var && !slot.value.p_byte.is_null() {
                *slot.value.p_byte
            } else {
                slot.value.byte_val
            };
            n.i64_val = v as i64;
        }
        SDT_SHORT => {
            n.kind = JsonKind::INT64;
            let v = if is_var && !slot.value.p_short.is_null() {
                *slot.value.p_short
            } else {
                slot.value.short_val
            };
            n.i64_val = v as i64;
        }
        SDT_UINT16 => {
            n.kind = JsonKind::UINT64;
            let v = if is_var && !slot.value.p_uint16.is_null() {
                *slot.value.p_uint16
            } else {
                slot.value.uint16_val
            };
            n.u64_val = v as u64;
        }
        SDT_INT => {
            n.kind = JsonKind::INT64;
            let v = if is_var && !slot.value.p_int.is_null() {
                *slot.value.p_int
            } else {
                slot.value.int_val
            };
            n.i64_val = v as i64;
        }
        SDT_UINT32 => {
            n.kind = JsonKind::UINT64;
            let v = if is_var && !slot.value.p_uint.is_null() {
                *slot.value.p_uint
            } else {
                slot.value.uint_val
            };
            n.u64_val = v as u64;
        }
        SDT_INT64 => {
            n.kind = JsonKind::INT64;
            let v = if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            };
            n.i64_val = v;
        }
        SDT_UINT64 => {
            n.kind = JsonKind::UINT64;
            let v = if is_var && !slot.value.p_uint64.is_null() {
                *slot.value.p_uint64
            } else {
                slot.value.uint64_val
            };
            n.u64_val = v;
        }
        SDT_INT_PTR => {
            n.kind = JsonKind::INT64;
            let v = if is_var && !slot.value.p_intptr.is_null() {
                *slot.value.p_intptr
            } else {
                slot.value.intptr_val
            };
            n.i64_val = v as i64;
        }
        SDT_PTR => {
            n.kind = JsonKind::UINT64;
            let v = if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            };
            n.u64_val = v as u64;
        }
        SDT_FLOAT => {
            n.kind = JsonKind::DOUBLE;
            let v = if is_var && !slot.value.p_float.is_null() {
                *slot.value.p_float
            } else {
                slot.value.float_val
            };
            n.dbl_val = v as f64;
        }
        SDT_DOUBLE => {
            n.kind = JsonKind::DOUBLE;
            let v = if is_var && !slot.value.p_double.is_null() {
                *slot.value.p_double
            } else {
                slot.value.double_val
            };
            n.dbl_val = v;
        }
        SDT_DATE_TIME => {
            n.kind = JsonKind::STRING;
            let v = if is_var && !slot.value.p_date.is_null() {
                *slot.value.p_date
            } else {
                slot.value.date_val
            };
            n.str_val = datetime::format_datetime_utf8(v, 1);
        }
        SDT_TEXT => {
            n.kind = JsonKind::STRING;
            let p = if is_var {
                if slot.value.pp_text.is_null() {
                    ptr::null()
                } else {
                    *slot.value.pp_text
                }
            } else {
                slot.value.text_ptr
            };
            if !p.is_null() {
                n.str_val = CStr::from_ptr(p).to_string_lossy().into_owned();
            }
        }
        SDT_BIN => {
            n.kind = JsonKind::BYTES;
            let bv = arg_bin_slice(&slot);
            if !bv.is_empty() {
                n.bin_val.extend_from_slice(bv);
            }
        }
        _ => n.kind = JsonKind::NULL,
    }
    NodePtr::from_owned(Box::into_raw(n))
}

/// 通过宿主分配单槽位复合对象包装（`NRS_MALLOC`），并增加句柄引用计数后写回返回值。
pub(crate) unsafe fn write_json_result(result: *mut MDataInf, borrowed_or_null: *const JsonHandle) {
    if result.is_null() {
        return;
    }
    let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
    let mut val = MDataValue::zeroed();
    if !box_ptr.is_null() {
        if !borrowed_or_null.is_null() {
            add_ref(as_node(borrowed_or_null as *mut JsonHandle));
            *box_ptr = borrowed_or_null as *mut JsonHandle;
        } else {
            *box_ptr = ptr::null_mut();
        }
        val.compound_data = box_ptr as *mut c_void;
    }
    let out = MDataInf {
        value: val,
        dt_data_type: JSON_DATA_TYPE,
    };
    ptr::write_unaligned(result, out);
}

/// 按节点运行时类型把 `JsonNode` 写回通用型返回值槽位（`SDT_ALL`）。
pub(crate) unsafe fn write_any_result(result: *mut MDataInf, n: *const JsonNode) {
    if result.is_null() {
        return;
    }
    value::write_null(result);
    if n.is_null()
        || matches!(
            (*n).kind,
            JsonKind::NULL | JsonKind::OBJECT | JsonKind::ARRAY
        )
    {
        write_json_result(result, as_handle_const(n));
        return;
    }
    let node = &*n;
    match node.kind {
        JsonKind::BOOL => value::write_bool(result, node.bool_val),
        JsonKind::INT64 => value::write_int64(result, node.i64_val),
        JsonKind::UINT64 => value::write_uint64(result, node.u64_val),
        JsonKind::DOUBLE => value::write_double(result, node.dbl_val),
        JsonKind::STRING => value::write_text(result, &node.str_val),
        JsonKind::BYTES => value::write_bytes(result, &node.bin_val),
        _ => write_json_result(result, ptr::null()),
    }
}

pub(crate) unsafe extern "C" fn string_sink(data: *const c_char, size: usize, ctx: *mut c_void) {
    if !ctx.is_null() && !data.is_null() && size > 0 {
        let out = &mut *(ctx as *mut String);
        let bytes = slice::from_raw_parts(data as *const u8, size);
        out.push_str(&String::from_utf8_lossy(bytes));
    }
}

pub(crate) unsafe extern "C" fn bytes_sink(data: *const c_char, size: usize, ctx: *mut c_void) {
    if !ctx.is_null() && !data.is_null() && size > 0 {
        let out = &mut *(ctx as *mut Vec<u8>);
        let bytes = slice::from_raw_parts(data as *const u8, size);
        out.extend_from_slice(bytes);
    }
}
