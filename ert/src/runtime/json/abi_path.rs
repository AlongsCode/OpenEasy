use core::ffi::c_char;
use core::ptr;

use edk::abi::{Bool, JsonHandle, JsonKind};

use super::*;
use crate::runtime::ffi_guard::guard_or;

pub unsafe extern "C" fn path_get(
    h: *const JsonHandle,
    path: *const c_char,
    plen: usize,
) -> *const JsonHandle {
    guard_or(ptr::null(), || {
        if h.is_null() || path.is_null() || plen == 0 {
            return ptr::null();
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return ptr::null();
        };
        let mut cur = as_node_const(h);
        for s in &segs {
            if cur.is_null() {
                return ptr::null();
            }
            let node = &*cur;
            if s.is_index {
                if node.kind != JsonKind::ARRAY {
                    return ptr::null();
                }
                let Some(idx0) = resolve_1based_index(s.index_1based, node.arr_val.len()) else {
                    return ptr::null();
                };
                cur = node.arr_val[idx0].get();
            } else {
                if node.kind != JsonKind::OBJECT {
                    return ptr::null();
                }
                let Some(&pos) = node.obj_index.get(&s.key) else {
                    return ptr::null();
                };
                cur = node.obj_entries[pos].1.get();
            }
        }
        as_handle_const(cur)
    })
}

pub unsafe extern "C" fn path_set(
    slot: *mut *mut JsonHandle,
    path: *const c_char,
    plen: usize,
    val: *const JsonHandle,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() || path.is_null() || plen == 0 {
            return 0;
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return 0;
        };
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };

        let mut cur = detach_slot(slot);
        for i in 0..(segs.len() - 1) {
            let s = &segs[i];
            let next = &segs[i + 1];
            let node = &mut *cur;
            if s.is_index {
                if s.index_1based <= 0 {
                    return 0;
                }
                if node.kind == JsonKind::NULL {
                    node.reset_payload(JsonKind::ARRAY);
                }
                if node.kind != JsonKind::ARRAY {
                    return 0;
                }
                let idx0_u64 = (s.index_1based as u64) - 1;
                if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                    return 0;
                }
                let idx0 = idx0_u64 as usize;
                while node.arr_val.len() <= idx0 {
                    node.arr_val.push(NodePtr::new_null());
                }
                cur = detach_ptr(&mut node.arr_val[idx0]);
            } else {
                if node.kind == JsonKind::NULL {
                    node.reset_payload(JsonKind::OBJECT);
                }
                if node.kind != JsonKind::OBJECT {
                    return 0;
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

        let last = &segs[segs.len() - 1];
        if last.is_index {
            let node = &mut *cur;
            if last.index_1based <= 0 {
                return 0;
            }
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::ARRAY);
            }
            if node.kind != JsonKind::ARRAY {
                return 0;
            }
            let idx0_u64 = (last.index_1based as u64) - 1;
            if idx0_u64 > (node.arr_val.len() as u64) + 4096 {
                return 0;
            }
            let idx0 = idx0_u64 as usize;
            while node.arr_val.len() <= idx0 {
                node.arr_val.push(NodePtr::new_null());
            }
            node.arr_val[idx0] = v;
            1
        } else {
            let node = &mut *cur;
            if node.kind == JsonKind::NULL {
                node.reset_payload(JsonKind::OBJECT);
            }
            if node.kind != JsonKind::OBJECT {
                return 0;
            }
            object_set_inplace(cur, &last.key, v);
            1
        }
    })
}

pub unsafe extern "C" fn path_remove(
    slot: *mut *mut JsonHandle,
    path: *const c_char,
    plen: usize,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() || (*slot).is_null() || path.is_null() || plen == 0 {
            return 0;
        }
        let ps = str_from_raw_c(path, plen);
        let Some(segs) = parse_path(&ps) else {
            return 0;
        };
        // Verify target exists before detaching (avoid unnecessary COW on miss!)
        if path_get(*slot, path, plen).is_null() {
            return 0;
        }
        let mut cur = detach_slot(slot);
        for i in 0..(segs.len() - 1) {
            let s = &segs[i];
            let node = &mut *cur;
            if s.is_index {
                if node.kind != JsonKind::ARRAY {
                    return 0;
                }
                let Some(idx0) = resolve_1based_index(s.index_1based, node.arr_val.len()) else {
                    return 0;
                };
                cur = detach_ptr(&mut node.arr_val[idx0]);
            } else {
                if node.kind != JsonKind::OBJECT {
                    return 0;
                }
                let Some(&pos) = node.obj_index.get(&s.key) else {
                    return 0;
                };
                cur = detach_ptr(&mut node.obj_entries[pos].1);
            }
        }
        let last = &segs[segs.len() - 1];
        if last.is_index {
            let node = &mut *cur;
            if node.kind != JsonKind::ARRAY {
                return 0;
            }
            let Some(idx0) = resolve_1based_index(last.index_1based, node.arr_val.len()) else {
                return 0;
            };
            node.arr_val.remove(idx0);
            1
        } else if object_remove_inplace(cur, &last.key) {
            1
        } else {
            0
        }
    })
}
