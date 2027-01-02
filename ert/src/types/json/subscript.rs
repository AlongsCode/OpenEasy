//! JSON 下标参数解析与多级链式写时复制写入实现。

use core::ffi::CStr;
use core::ptr;

use edk::abi::*;

use crate::runtime::json::{
    abi_impl, as_handle_const, as_node_const, detach_ptr, detach_slot, object_set_inplace,
    resolve_1based_index, JsonNode, NodePtr,
};
use crate::runtime::value;

use super::{extract_handle, JSON_LOCAL_DT};

pub(crate) struct SubscriptKey {
    pub(crate) valid: bool,
    pub(crate) is_index: bool,
    pub(crate) key: String,
    pub(crate) index_1based: i64,
}

impl Default for SubscriptKey {
    fn default() -> Self {
        Self {
            valid: false,
            is_index: false,
            key: String::new(),
            index_1based: 0,
        }
    }
}

pub(crate) unsafe fn parse_subscript_arg(arg: &MDataInf) -> SubscriptKey {
    let slot = value::copy_slot(arg);
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base = slot.dt_data_type & !DT_IS_VAR;
    let mut out = SubscriptKey::default();
    match base {
        SDT_TEXT => {
            let s = if is_var {
                if slot.value.pp_text.is_null() {
                    ptr::null()
                } else {
                    *slot.value.pp_text
                }
            } else {
                slot.value.text_ptr
            };
            out.valid = true;
            out.is_index = false;
            if !s.is_null() {
                out.key = CStr::from_ptr(s).to_string_lossy().into_owned();
            }
            out
        }
        SDT_BYTE => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_byte.is_null() {
                *slot.value.p_byte
            } else {
                slot.value.byte_val
            }) as i64;
            out
        }
        SDT_SHORT => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_short.is_null() {
                *slot.value.p_short
            } else {
                slot.value.short_val
            }) as i64;
            out
        }
        SDT_UINT16 => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_uint16.is_null() {
                *slot.value.p_uint16
            } else {
                slot.value.uint16_val
            }) as i64;
            out
        }
        SDT_INT => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_int.is_null() {
                *slot.value.p_int
            } else {
                slot.value.int_val
            }) as i64;
            out
        }
        SDT_UINT32 => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_uint.is_null() {
                *slot.value.p_uint
            } else {
                slot.value.uint_val
            }) as i64;
            out
        }
        SDT_INT64 => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = if is_var && !slot.value.p_int64.is_null() {
                *slot.value.p_int64
            } else {
                slot.value.int64_val
            };
            out
        }
        SDT_UINT64 => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_uint64.is_null() {
                *slot.value.p_uint64
            } else {
                slot.value.uint64_val
            }) as i64;
            out
        }
        SDT_INT_PTR => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_intptr.is_null() {
                *slot.value.p_intptr
            } else {
                slot.value.intptr_val
            }) as i64;
            out
        }
        SDT_PTR => {
            out.valid = true;
            out.is_index = true;
            out.index_1based = (if is_var && !slot.value.p_uintptr.is_null() {
                *slot.value.p_uintptr
            } else {
                slot.value.uintptr_val
            }) as i64;
            out
        }
        SDT_FLOAT => {
            let d = (if is_var && !slot.value.p_float.is_null() {
                *slot.value.p_float
            } else {
                slot.value.float_val
            }) as f64;
            out.valid = true;
            out.is_index = true;
            out.index_1based = d as i64;
            out
        }
        SDT_DOUBLE => {
            let d = if is_var && !slot.value.p_double.is_null() {
                *slot.value.p_double
            } else {
                slot.value.double_val
            };
            out.valid = true;
            out.is_index = true;
            out.index_1based = d as i64;
            out
        }
        JSON_DATA_TYPE | JSON_LOCAL_DT => {
            let n = as_node_const(extract_handle(&slot));
            if n.is_null() {
                return out;
            }
            if (*n).kind == JsonKind::STRING {
                out.valid = true;
                out.is_index = false;
                out.key = (*n).str_val.clone();
                return out;
            }
            let mut iv = 0i64;
            if matches!(
                (*n).kind,
                JsonKind::INT64 | JsonKind::UINT64 | JsonKind::DOUBLE
            ) && abi_impl::get_i64(as_handle_const(n), &mut iv) != 0
            {
                out.valid = true;
                out.is_index = true;
                out.index_1based = iv;
                return out;
            }
            out
        }
        _ => out,
    }
}

pub(crate) unsafe fn json_set_chain_impl(
    slot: *mut *mut JsonHandle,
    val: NodePtr,
    keys: &[SubscriptKey],
    report_err: bool,
) -> bool {
    if slot.is_null() || keys.is_empty() {
        return false;
    }
    for k in keys {
        if !k.valid {
            if report_err {
                edk::host::report_error("JSON 下标必须为文本型键名或整数型索引");
            }
            return false;
        }
        if k.is_index && k.index_1based == 0 {
            if report_err {
                edk::host::report_error("JSON 数组下标不能为 0（数组采用 1 基索引或负数倒数）");
            }
            return false;
        }
    }

    let mut cur = detach_slot(slot);
    for i in 0..(keys.len() - 1) {
        let s = &keys[i];
        let next = &keys[i + 1];
        let node = &mut *cur;
        if s.is_index {
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::ARRAY);
            }
            if node.kind != JsonKind::ARRAY {
                if report_err {
                    edk::host::report_error("无法对非数组 JSON 节点使用整数下标写入");
                }
                return false;
            }
            let idx0 = if s.index_1based > 0 {
                let idx0_u64 = (s.index_1based as u64) - 1;
                if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                    if report_err {
                        edk::host::report_error("JSON 数组下标超出允许自动扩容范围");
                    }
                    return false;
                }
                let u = idx0_u64 as usize;
                while node.arr_val.len() <= u {
                    node.arr_val.push(NodePtr::new_null());
                }
                u
            } else {
                let Some(u) = resolve_1based_index(s.index_1based, node.arr_val.len()) else {
                    if report_err {
                        edk::host::report_error("JSON 数组负下标越界");
                    }
                    return false;
                };
                u
            };
            cur = detach_ptr(&mut node.arr_val[idx0]);
        } else {
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::OBJECT);
            }
            if node.kind != JsonKind::OBJECT {
                if report_err {
                    edk::host::report_error("无法对非对象 JSON 节点使用文本键名写入");
                }
                return false;
            }
            if let Some(&pos) = node.obj_index.get(&s.key) {
                cur = detach_ptr(&mut node.obj_entries[pos].1);
            } else {
                let mut child = Box::new(JsonNode::new_null());
                child.kind = if next.is_index {
                    JsonKind::ARRAY
                } else {
                    JsonKind::OBJECT
                };
                let child_raw = Box::into_raw(child);
                let pos = node.obj_entries.len();
                node.obj_index.insert(s.key.clone(), pos);
                node.obj_entries
                    .push((s.key.clone(), NodePtr::from_owned(child_raw)));
                cur = child_raw;
            }
        }
    }

    let last = &keys[keys.len() - 1];
    if last.is_index {
        let node = &mut *cur;
        if node.kind == JsonKind::NULL {
            node.reset_payload(JsonKind::ARRAY);
        }
        if node.kind != JsonKind::ARRAY {
            if report_err {
                edk::host::report_error("无法对非数组 JSON 节点使用整数下标写入");
            }
            return false;
        }
        let idx0 = if last.index_1based > 0 {
            let idx0_u64 = (last.index_1based as u64) - 1;
            if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                if report_err {
                    edk::host::report_error("JSON 数组下标超出允许自动扩容范围");
                }
                return false;
            }
            let u = idx0_u64 as usize;
            while node.arr_val.len() <= u {
                node.arr_val.push(NodePtr::new_null());
            }
            u
        } else {
            let Some(u) = resolve_1based_index(last.index_1based, node.arr_val.len()) else {
                if report_err {
                    edk::host::report_error("JSON 数组负下标越界");
                }
                return false;
            };
            u
        };
        node.arr_val[idx0] = val;
        true
    } else {
        let node = &mut *cur;
        if node.kind == JsonKind::NULL {
            node.reset_payload(JsonKind::OBJECT);
        }
        if node.kind != JsonKind::OBJECT {
            if report_err {
                edk::host::report_error("无法对非对象 JSON 节点使用文本键名写入");
            }
            return false;
        }
        object_set_inplace(cur, &last.key, val);
        true
    }
}
