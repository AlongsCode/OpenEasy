//! 数据类型 51「JSON」 (Json, `0x0001_0034`) 与全部 48 条成员命令（槽位 `694..=737`, `739..=742`）。
//! 1 个隐藏指针宽度成员（`edk::abi::JsonHandle*`），零 MFC/Win32 依赖，
//! 与 `krnln_next/types/type_051_json.cpp` 保持 100% 元数据与行为一致。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;

use edk::abi::*;

use crate::runtime::json::{
    abi_impl, add_ref, as_handle_const, as_node, as_node_const, detach_ptr, detach_slot,
    object_set_inplace, resolve_1based_index, JsonNode, NodePtr,
};
use crate::runtime::{datetime, value};

static ELEMENTS: [LibDataTypeElement; 1] = [edk::edk_struct_field!(
    "句柄",
    "handle",
    SDT_PTR,
    "内部 COW JSON 句柄",
    ElementState::HIDDEN,
    0
)];

const MEMBER_COMMANDS: &[i32] = crate::commands::member_slots(51);

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("JSON"),
    eg_name: edk::cstr!("Json"),
    explain: edk::cstr!("标准跨平台 JSON / 有序键值对与动态数组容器（核心库固定类型 0x00010034，支持 COW 写时复制、路径存取与跨支持库 C-ABI 强类型互通）"),
    cmd_count: MEMBER_COMMANDS.len() as i32,
    cmds_index: crate::commands::member_ptr(MEMBER_COMMANDS),
    state: DataTypeState(DataTypeState::OS_WIN.raw() | DataTypeState::OS_LINUX.raw()),
    unit_bmp_id: 0,
    event_count: 0,
    event_begin: ptr::null(),
    property_count: 0,
    property_begin: ptr::null(),
    get_interface: None,
    element_count: 1,
    element_begin: ELEMENTS.as_ptr(),
};

const JSON_LOCAL_DT: DataType = local_type(51);
pub(crate) const JSON_CMD_OS: CommandState =
    CommandState(CommandState::OS_WIN.raw() | CommandState::OS_LINUX.raw());
pub(crate) const ANY_OPT_STATE: ArgState =
    ArgState(ArgState::RECEIVE_ALL_TYPE.raw() | ArgState::DEFAULT_VALUE_EMPTY.raw());

// 1. Safe Argument Extraction & Conversion Helpers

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

/// Converts any EPL `MDataInf` (scalar, text, bin, nested JSON, or 1D/ND array) into a `NodePtr`.
pub(crate) unsafe fn node_from_mdata(arg: &MDataInf) -> NodePtr {
    let slot = value::copy_slot(arg);
    let is_ary = (slot.dt_data_type & DT_IS_ARY) != 0;
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let dt = slot.dt_data_type & !(DT_IS_ARY | DT_IS_VAR);

    // 1. Check for EPL array (`AS_RECEIVE_ALL_TYPE` without `AS_RECEIVE_VAR`: 0x20000000 means array)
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
                    let box_ptr =
                        ptr::read_unaligned(elem_base.add(i * size_of::<*mut c_void>()) as *const *const c_void);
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

    // 2. Nested JSON object (O(1) COW retain!)
    if dt == JSON_DATA_TYPE || dt == JSON_LOCAL_DT {
        let h = extract_handle(&slot);
        if h.is_null() {
            return NodePtr::new_null();
        }
        return NodePtr::from_borrowed(as_node_const(h));
    }

    // 3. Standard EPL scalar / text / bin / date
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

/// Allocates the 1-slot host compound box (`NRS_MALLOC`) and returns a retained handle.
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

/// Packs a `JsonNode` into `MDataInf` with its actual runtime type (for `通用型` / `SDT_ALL`).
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

#[cfg(test)]
mod tests {
    use super::*;
    use core::sync::atomic::{AtomicI32, Ordering};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::ffi::CString;
    use std::sync::{Mutex, OnceLock};

    static ERR_COUNT: AtomicI32 = AtomicI32::new(0);

    fn alloc_map() -> &'static Mutex<HashMap<usize, Layout>> {
        static MAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();
        MAP.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        p2: NotifyParam,
    ) -> NotifyRet {
        match msg {
            NotifySys::NRS_MALLOC => {
                let sz = p1.max(1);
                let layout = Layout::from_size_align(sz, 8).unwrap();
                let ptr = alloc_zeroed(layout);
                if !ptr.is_null() {
                    alloc_map().lock().unwrap().insert(ptr as usize, layout);
                }
                ptr as usize
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    if let Some(layout) = alloc_map().lock().unwrap().remove(&p1) {
                        dealloc(p1 as *mut u8, layout);
                    }
                }
                0
            }
            NotifySys::NRS_RUNTIME_ERR => {
                ERR_COUNT.fetch_add(1, Ordering::SeqCst);
                0
            }
            NotifySys::NAS_GET_JSON_VTABLE => {
                let info = &*crate::edk_lib_info();
                if let Some(n) = info.notify {
                    n(NotifyLib::NAS_GET_JSON_VTABLE, p1, p2)
                } else {
                    0
                }
            }
            _ => 0,
        }
    }

    struct TestJsonBox {
        slot: *mut JsonHandle,
    }

    impl TestJsonBox {
        fn new() -> Self {
            let mut b = Self {
                slot: ptr::null_mut(),
            };
            call_cmd(694, &mut [b.arg()]);
            b
        }

        fn arg(&mut self) -> MDataInf {
            let mut m = MDataInf::zeroed();
            m.dt_data_type = JSON_DATA_TYPE;
            m.value.compound_data = (&mut self.slot as *mut *mut JsonHandle) as *mut c_void;
            m
        }
    }

    impl Drop for TestJsonBox {
        fn drop(&mut self) {
            call_cmd(696, &mut [self.arg()]);
        }
    }

    fn call_cmd(slot: usize, args: &mut [MDataInf]) -> MDataInf {
        let info = unsafe { &*crate::edk_lib_info() };
        let fns = unsafe { slice::from_raw_parts(info.cmds_func, info.cmd_count as usize) };
        let mut r = MDataInf::zeroed();
        unsafe {
            fns[slot](
                &mut r,
                args.len() as i32,
                if args.is_empty() {
                    ptr::null_mut()
                } else {
                    args.as_mut_ptr()
                },
            );
        }
        r
    }

    fn free_returned_json(r: &mut MDataInf) {
        let copy = value::copy_slot(r);
        let box_ptr = unsafe { copy.value.compound_data };
        if !box_ptr.is_null() {
            let mut a = MDataInf::zeroed();
            a.dt_data_type = JSON_DATA_TYPE;
            a.value.compound_data = box_ptr;
            call_cmd(696, &mut [a]);
            edk::host::free(box_ptr);
        }
    }

    fn mk_text(cs: &CString) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = cs.as_ptr() as *mut c_char;
        m
    }

    fn mk_i32(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn mk_bool(v: bool) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = if v { 1 } else { 0 };
        m
    }

    #[test]
    fn json_metadata_notify_1035_and_all_44_commands() {
        let _lock = crate::TEST_HOST_LOCK
            .lock()
            .unwrap_or_else(|e| e.into_inner());
        let prev = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_notify_sys));

        let info = unsafe { &*crate::edk_lib_info() };
        assert!(info.data_type_count >= 54);
        assert_eq!(info.cmd_count, crate::commands::COMMANDS.len() as i32);

        // Type [51] metadata
        let jt = unsafe { &*info.data_type.add(51) };
        assert_eq!(unsafe { CStr::from_ptr(jt.name).to_str().unwrap() }, "JSON");
        assert_eq!(
            unsafe { CStr::from_ptr(jt.eg_name).to_str().unwrap() },
            "Json"
        );
        assert_eq!(jt.cmd_count, 48);
        assert_eq!(jt.element_count, 1);

        // NotifyLib 1035 & edk::host::json_vtable()
        let vt_host = edk::host::json_vtable();
        assert!(!vt_host.is_null());
        assert_eq!(
            vt_host,
            crate::runtime::json::vtable() as *const JsonVTable
        );

        // Parse BOM + UTF-8 + Emoji surrogate pair + 64-bit int
        let mut j = TestJsonBox::new();
        assert_eq!(unsafe { call_cmd(702, &mut [j.arg()]).value.int_val }, 0);
        assert_eq!(unsafe { call_cmd(704, &mut [j.arg()]).value.bool_val }, 1);

        let sample = CString::new("\u{FEFF}{\"name\":\"张三\\uD83D\\uDE00\",\"age\":28,\"big\":9007199254740993,\"pi\":3.14159,\"ok\":true,\"nil\":null,\"tags\":[\"Rust\",\"网络\"]}").unwrap();
        let r = call_cmd(697, &mut [j.arg(), mk_text(&sample)]);
        assert_eq!(unsafe { r.value.bool_val }, 1);
        assert_eq!(unsafe { call_cmd(702, &mut [j.arg()]).value.int_val }, 8);
        assert_eq!(unsafe { call_cmd(703, &mut [j.arg()]).value.int_val }, 7);

        let k_name = CString::new("name").unwrap();
        let k_age = CString::new("age").unwrap();
        let k_big = CString::new("big").unwrap();
        let k_pi = CString::new("pi").unwrap();
        let k_ok = CString::new("ok").unwrap();
        let k_miss = CString::new("missing").unwrap();
        let def_s = CString::new("默认").unwrap();

        let r = call_cmd(707, &mut [j.arg(), mk_text(&k_name), MDataInf::zeroed()]);
        assert_eq!(value::read_text_lossy(&r), "张三😀");
        edk::host::free(unsafe { r.value.text_ptr as *mut c_void });

        let r = call_cmd(708, &mut [j.arg(), mk_text(&k_age), MDataInf::zeroed()]);
        assert_eq!(unsafe { r.value.int_val }, 28);

        let r = call_cmd(709, &mut [j.arg(), mk_text(&k_big), MDataInf::zeroed()]);
        assert_eq!(unsafe { r.value.int64_val }, 9_007_199_254_740_993i64);

        let r = call_cmd(710, &mut [j.arg(), mk_text(&k_pi), MDataInf::zeroed()]);
        assert!((unsafe { r.value.double_val } - 3.14159).abs() < 1e-9);

        let r = call_cmd(711, &mut [j.arg(), mk_text(&k_ok), MDataInf::zeroed()]);
        assert_eq!(unsafe { r.value.bool_val }, 1);

        let r = call_cmd(707, &mut [j.arg(), mk_text(&k_miss), mk_text(&def_s)]);
        assert_eq!(value::read_text_lossy(&r), "默认");
        edk::host::free(unsafe { r.value.text_ptr as *mut c_void });

        // Keys insertion order (715)
        let r = call_cmd(715, &mut [j.arg()]);
        let kary = unsafe { r.value.ary_data };
        assert!(!kary.is_null());
        unsafe {
            let hdr = value::parse_array_header(kary).unwrap();
            assert_eq!(hdr.total_elems, 7);
            let ptrs = hdr.data_ptr as *const *const c_char;
            assert_eq!(CStr::from_ptr(*ptrs.add(0)).to_str().unwrap(), "name");
            assert_eq!(CStr::from_ptr(*ptrs.add(6)).to_str().unwrap(), "tags");
            value::free_array_and_elements(kary, SDT_TEXT);
        }

        // Invalid parse preserves previous object & records GetLastError (733)
        let bad = CString::new("{\"a\":[1,2,}").unwrap();
        assert_eq!(
            unsafe { call_cmd(697, &mut [j.arg(), mk_text(&bad)]).value.bool_val },
            0
        );
        let r = call_cmd(733, &mut [j.arg()]);
        assert!(!value::read_text_lossy(&r).is_empty());
        edk::host::free(unsafe { r.value.text_ptr as *mut c_void });
        assert_eq!(unsafe { call_cmd(703, &mut [j.arg()]).value.int_val }, 7);

        // ToBin(indent=2) -> ParseBin -> Equals (700, 698, 732)
        let r_bin = call_cmd(700, &mut [j.arg(), mk_i32(2)]);
        let mut j2 = TestJsonBox::new();
        let mut bin_arg = MDataInf::zeroed();
        bin_arg.dt_data_type = SDT_BIN;
        bin_arg.value.bin_ptr = unsafe { r_bin.value.bin_ptr };
        assert_eq!(
            unsafe { call_cmd(698, &mut [j2.arg(), bin_arg]).value.bool_val },
            1
        );
        edk::host::free(unsafe { r_bin.value.bin_ptr as *mut c_void });
        assert_eq!(
            unsafe { call_cmd(732, &mut [j.arg(), j2.arg()]).value.bool_val },
            1
        );

        // cmd[90] 到文本(JSON) + file_io::arg_to_text + value::format_mdata_debug
        let r_str = call_cmd(90, &mut [j.arg()]);
        let s90 = value::read_text_lossy(&r_str);
        assert!(s90.contains("\"age\":28"));
        edk::host::free(unsafe { r_str.value.text_ptr as *mut c_void });
        assert!(crate::runtime::file_io::arg_to_text(&j.arg()).contains("\"age\":28"));
        assert!(value::format_mdata_debug(&j.arg()).contains("\"age\":28"));

        // COW Copy (695) + SetPath (730) + GetPath (729) + AsText (728) + RemovePath (731)
        let mut a = TestJsonBox::new();
        let mut b = TestJsonBox::new();
        let p_user = CString::new("user.name").unwrap();
        let v_alice = CString::new("Alice").unwrap();
        let v_bob = CString::new("Bob").unwrap();
        assert_eq!(
            unsafe { call_cmd(730, &mut [a.arg(), mk_text(&p_user), mk_text(&v_alice)]).value.bool_val },
            1
        );
        call_cmd(695, &mut [b.arg(), a.arg()]);
        assert!(!a.slot.is_null());
        assert_eq!(a.slot, b.slot);
        assert_eq!(
            unsafe { call_cmd(730, &mut [b.arg(), mk_text(&p_user), mk_text(&v_bob)]).value.bool_val },
            1
        );
        assert_ne!(a.slot, b.slot);
        let mut ga = call_cmd(729, &mut [a.arg(), mk_text(&p_user)]);
        let ta = call_cmd(728, &mut [ga, MDataInf::zeroed()]);
        assert_eq!(value::read_text_lossy(&ta), "Alice");
        edk::host::free(unsafe { ta.value.text_ptr as *mut c_void });
        free_returned_json(&mut ga);

        // Array methods: SetArray(717), Push(719), InsertAt(722), SetAt(721), RemoveAt(723), At(720)
        let mut arr = TestJsonBox::new();
        call_cmd(717, &mut [arr.arg()]);
        call_cmd(719, &mut [arr.arg(), mk_i32(100)]);
        call_cmd(719, &mut [arr.arg(), mk_i32(300)]);
        call_cmd(722, &mut [arr.arg(), mk_i32(2), mk_i32(200)]);
        let rt = call_cmd(699, &mut [arr.arg(), MDataInf::zeroed()]);
        assert_eq!(value::read_text_lossy(&rt), "[100,200,300]");
        edk::host::free(unsafe { rt.value.text_ptr as *mut c_void });
        call_cmd(721, &mut [arr.arg(), mk_i32(-1), mk_i32(999)]);
        call_cmd(723, &mut [arr.arg(), mk_i32(1)]);
        let rt = call_cmd(699, &mut [arr.arg(), MDataInf::zeroed()]);
        assert_eq!(value::read_text_lossy(&rt), "[200,999]");
        edk::host::free(unsafe { rt.value.text_ptr as *mut c_void });

        // Chain Get/Set (734..737) + strict runtime error check
        let mut ch = TestJsonBox::new();
        let k_users = CString::new("users").unwrap();
        let v_zs = CString::new("张三").unwrap();
        assert_eq!(
            unsafe {
                call_cmd(
                    737,
                    &mut [
                        ch.arg(),
                        mk_text(&v_zs),
                        mk_text(&k_users),
                        mk_i32(2),
                        mk_text(&k_name),
                    ],
                )
                .value
                .bool_val
            },
            1
        );
        let r_ch = call_cmd(
            736,
            &mut [ch.arg(), mk_text(&k_users), mk_i32(2), mk_text(&k_name)],
        );
        let r_ch_dt = r_ch.dt_data_type;
        assert_eq!(r_ch_dt, SDT_TEXT);
        assert_eq!(value::read_text_lossy(&r_ch), "张三");
        edk::host::free(unsafe { r_ch.value.text_ptr as *mut c_void });

        let errs0 = ERR_COUNT.load(Ordering::SeqCst);
        let k_bad = CString::new("no_such_key").unwrap();
        let mut r_err = call_cmd(736, &mut [ch.arg(), mk_text(&k_bad)]);
        assert_eq!(ERR_COUNT.load(Ordering::SeqCst), errs0 + 1);
        free_returned_json(&mut r_err);

        // Non-strict GetAny (734) missing key -> silent null, NO error
        let mut r_ns = call_cmd(734, &mut [ch.arg(), mk_text(&k_bad), mk_bool(false)]);
        assert_eq!(ERR_COUNT.load(Ordering::SeqCst), errs0 + 1);
        let r_ns_dt = r_ns.dt_data_type;
        assert_eq!(r_ns_dt, JSON_DATA_TYPE);
        free_returned_json(&mut r_ns);

        // SetAny (735) & GetAny (734) on array
        let mut lst = TestJsonBox::new();
        assert_eq!(
            unsafe { call_cmd(735, &mut [lst.arg(), mk_i32(1), mk_text(&v_zs)]).value.bool_val },
            1
        );
        let r_lst = call_cmd(734, &mut [lst.arg(), mk_i32(1), MDataInf::zeroed()]);
        assert_eq!(value::read_text_lossy(&r_lst), "张三");
        edk::host::free(unsafe { r_lst.value.text_ptr as *mut c_void });

        // Additional coverage: Set(705), Get(706), GetBin(712), Contains(713), Remove(714),
        // Merge(716), SetObject(718), Clear(701), At(720), AsInt..AsBool(724..727),
        // RemovePath(731), EPL 1D int array -> JSON array, WriteLine(170) & WriteText(168),
        // and cross-library C function-table calls via NotifyLib(1035).
        let mut obj = TestJsonBox::new();
        call_cmd(718, &mut [obj.arg()]);
        let k_a = CString::new("a").unwrap();
        let k_b = CString::new("b").unwrap();
        let k_bin = CString::new("payload").unwrap();
        let k_self = CString::new("self").unwrap();
        let k_nums = CString::new("nums").unwrap();
        assert_eq!(
            unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_a), mk_i32(42)]).value.bool_val },
            1
        );
        assert_eq!(
            unsafe { call_cmd(713, &mut [obj.arg(), mk_text(&k_a)]).value.bool_val },
            1
        );
        let mut got_a = call_cmd(706, &mut [obj.arg(), mk_text(&k_a)]);
        assert_eq!(
            unsafe { call_cmd(724, &mut [got_a, MDataInf::zeroed()]).value.int_val },
            42
        );
        assert_eq!(
            unsafe { call_cmd(725, &mut [got_a, MDataInf::zeroed()]).value.int64_val },
            42
        );
        assert!(
            (unsafe { call_cmd(726, &mut [got_a, MDataInf::zeroed()]).value.double_val } - 42.0)
                .abs()
                < 1e-9
        );
        assert_eq!(
            unsafe { call_cmd(727, &mut [got_a, MDataInf::zeroed()]).value.bool_val },
            1
        );
        free_returned_json(&mut got_a);

        // Merge(716) overwrite=false vs overwrite=true
        let mut src_m = TestJsonBox::new();
        call_cmd(705, &mut [src_m.arg(), mk_text(&k_a), mk_i32(999)]);
        call_cmd(705, &mut [src_m.arg(), mk_text(&k_b), mk_i32(7)]);
        assert_eq!(
            unsafe { call_cmd(716, &mut [obj.arg(), src_m.arg(), mk_bool(false)]).value.bool_val },
            1
        );
        assert_eq!(
            unsafe { call_cmd(708, &mut [obj.arg(), mk_text(&k_a), MDataInf::zeroed()]).value.int_val },
            42
        );
        assert_eq!(
            unsafe { call_cmd(708, &mut [obj.arg(), mk_text(&k_b), MDataInf::zeroed()]).value.int_val },
            7
        );
        assert_eq!(
            unsafe { call_cmd(716, &mut [obj.arg(), src_m.arg(), mk_bool(true)]).value.bool_val },
            1
        );
        assert_eq!(
            unsafe { call_cmd(708, &mut [obj.arg(), mk_text(&k_a), MDataInf::zeroed()]).value.int_val },
            999
        );

        // Self-assignment j.Set("self", j) COW safety + Remove(714) + Clear(701)
        let self_arg = obj.arg();
        assert_eq!(
            unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_self), self_arg]).value.bool_val },
            1
        );
        assert_eq!(
            unsafe { call_cmd(714, &mut [obj.arg(), mk_text(&k_self)]).value.bool_val },
            1
        );

        // Binary payload with embedded NUL roundtrip (705 + 712)
        let raw_payload = b"\x00\x01\x02\xFFhello";
        let ebin_ptr = edk::host::clone_bin(raw_payload);
        let mut ebin_arg = MDataInf::zeroed();
        ebin_arg.dt_data_type = SDT_BIN;
        ebin_arg.value.bin_ptr = ebin_ptr;
        assert_eq!(
            unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_bin), ebin_arg]).value.bool_val },
            1
        );
        edk::host::free(ebin_ptr as *mut c_void);
        let r_got_bin = call_cmd(712, &mut [obj.arg(), mk_text(&k_bin)]);
        assert_eq!(
            unsafe { edk::marshal::bin_to_slice(r_got_bin.value.bin_ptr) },
            raw_payload
        );
        edk::host::free(unsafe { r_got_bin.value.bin_ptr as *mut c_void });

        // EPL 1D int array -> JSON Array + At(-1) + RemovePath(731)
        let int_ary = edk::host::clone_array(&[10i32, 20, 30]);
        let mut ary_arg = MDataInf::zeroed();
        ary_arg.dt_data_type = SDT_INT | DT_IS_ARY;
        ary_arg.value.ary_data = int_ary;
        assert_eq!(
            unsafe { call_cmd(705, &mut [obj.arg(), mk_text(&k_nums), ary_arg]).value.bool_val },
            1
        );
        edk::host::free(int_ary);
        let mut sub_nums = call_cmd(706, &mut [obj.arg(), mk_text(&k_nums)]);
        let mut last_elem = call_cmd(720, &mut [sub_nums, mk_i32(-1)]);
        assert_eq!(
            unsafe { call_cmd(724, &mut [last_elem, MDataInf::zeroed()]).value.int_val },
            30
        );
        free_returned_json(&mut last_elem);
        free_returned_json(&mut sub_nums);
        let p_rm = CString::new("nums[2]").unwrap();
        assert_eq!(
            unsafe { call_cmd(731, &mut [obj.arg(), mk_text(&p_rm)]).value.bool_val },
            1
        );

        // Quoted dotted key path + 写文本行 (cmd 170) on memory file roundtrip
        let mut doc = TestJsonBox::new();
        let p_dot = CString::new("cfg['api.v1.url']").unwrap();
        let v_url = CString::new("https://example.com").unwrap();
        assert_eq!(
            unsafe { call_cmd(730, &mut [doc.arg(), mk_text(&p_dot), mk_text(&v_url)]).value.bool_val },
            1
        );
        let mf = crate::runtime::file_io::open_memory();
        assert!(mf > 0);
        assert_eq!(
            unsafe { call_cmd(170, &mut [mk_i32(mf), doc.arg()]).value.bool_val },
            1
        );
        assert!(crate::runtime::file_io::seek(mf, 1, 0));
        assert_eq!(
            crate::runtime::file_io::read_line(mf),
            r#"{"cfg":{"api.v1.url":"https://example.com"}}"#
        );
        crate::runtime::file_io::close(mf);

        // Clear(701) resets to Null
        call_cmd(701, &mut [doc.arg()]);
        assert_eq!(unsafe { call_cmd(702, &mut [doc.arg()]).value.int_val }, 0);

        // Direct cross-library C function-table call via NotifyLib(1035)
        unsafe {
            let vt = &*vt_host;
            let mut h = (vt.create_null)();
            (vt.set_empty_object)(&mut h);
            let mut hv = (vt.create_null)();
            (vt.set_i64)(&mut hv, 2026);
            assert_eq!((vt.obj_set)(&mut h, b"year".as_ptr() as *const c_char, 4, hv), 1);
            let mut out = String::new();
            assert_eq!(
                (vt.stringify)(h, 0, Some(string_sink), &mut out as *mut String as *mut c_void),
                1
            );
            assert_eq!(out, r#"{"year":2026}"#);
            (vt.release)(hv);
            (vt.release)(h);
        }

        edk::host::set_notify_sys(prev);
    }
}
