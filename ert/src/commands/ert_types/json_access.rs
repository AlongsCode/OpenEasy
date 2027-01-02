use core::ffi::{c_char, c_void};
use core::ptr;
use crate::runtime::json::{
    abi_impl, as_handle, as_node_const, resolve_1based_index, set_last_error, struct_codec,
    NodePtr,
};
use crate::runtime::value;
use crate::types::json::{
    arg_bool, arg_double, arg_i64, arg_int, arg_raw_ptr, arg_text_owned, extract_handle,
    extract_slot, json_set_chain_impl, node_from_mdata, parse_subscript_arg, string_sink,
    write_any_result, write_json_result,
};
use edk::abi::*;

pub(crate) fn set_array(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                abi_impl::set_empty_array(slot);
            }
        }
    }
}

pub(crate) fn push(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.is_empty() {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let val = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = abi_impl::arr_push(slot, as_handle(val.get()));
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn at(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let idx1 = args.get(1).map_or(0, |a| arg_int(a, 0));
        let child = if abi_impl::kind(h) == JsonKind::ARRAY {
            resolve_1based_index(idx1 as i64, abi_impl::size(h))
                .map_or(ptr::null(), |idx0| abi_impl::arr_get(h, idx0))
        } else {
            ptr::null()
        };
        write_json_result(ret, child);
    }
}

pub(crate) fn set_at(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() || (*slot).is_null() {
            return;
        }
        let idx1 = arg_int(&args[1], 0);
        if abi_impl::kind(*slot) != JsonKind::ARRAY {
            return;
        }
        let Some(idx0) = resolve_1based_index(idx1 as i64, abi_impl::size(*slot)) else {
            return;
        };
        let val = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = abi_impl::arr_set(slot, idx0, as_handle(val.get()));
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn insert_at(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let idx1 = arg_int(&args[1], 0);
        if idx1 < 1 {
            return;
        }
        let val = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = abi_impl::arr_insert(slot, (idx1 - 1) as usize, as_handle(val.get()));
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn remove_at(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() || (*slot).is_null() {
            return;
        }
        let idx1 = arg_int(&args[1], 0);
        if abi_impl::kind(*slot) != JsonKind::ARRAY {
            return;
        }
        let Some(idx0) = resolve_1based_index(idx1 as i64, abi_impl::size(*slot)) else {
            return;
        };
        let ok = abi_impl::arr_remove(slot, idx0);
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn as_int(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let def = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_int(a, 0),
            _ => 0,
        };
        let mut v = 0i64;
        let res = if !h.is_null() && abi_impl::get_i64(h, &mut v) != 0 {
            v as i32
        } else {
            def
        };
        value::write_int(ret, res);
    }
}

pub(crate) fn as_int64(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let def = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_i64(a, 0),
            _ => 0,
        };
        let mut v = 0i64;
        let res = if !h.is_null() && abi_impl::get_i64(h, &mut v) != 0 {
            v
        } else {
            def
        };
        value::write_int64(ret, res);
    }
}

pub(crate) fn as_double(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let def = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_double(a, 0.0),
            _ => 0.0,
        };
        let mut v = 0.0f64;
        let res = if !h.is_null() && abi_impl::get_double(h, &mut v) != 0 {
            v
        } else {
            def
        };
        value::write_double(ret, res);
    }
}

pub(crate) fn as_bool(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let def = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_bool(a, false),
            _ => false,
        };
        let mut v: Bool = 0;
        let res = if !h.is_null() && abi_impl::get_bool(h, &mut v) != 0 {
            v != 0
        } else {
            def
        };
        value::write_bool(ret, res);
    }
}

pub(crate) fn as_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let def = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_text_owned(a),
            _ => String::new(),
        };
        let mut out = String::new();
        if !h.is_null()
            && abi_impl::get_string(h, Some(string_sink), &mut out as *mut String as *mut c_void)
                != 0
        {
            value::write_text(ret, &out);
        } else {
            value::write_text(ret, &def);
        }
    }
}

pub(crate) fn get_path(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let path = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let child = abi_impl::path_get(h, path.as_ptr() as *const c_char, path.len());
        write_json_result(ret, child);
    }
}

pub(crate) fn set_path(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let path = arg_text_owned(&args[1]);
        let val = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = abi_impl::path_set(
            slot,
            path.as_ptr() as *const c_char,
            path.len(),
            as_handle(val.get()),
        );
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn remove_path(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        let path = arg_text_owned(&args[1]);
        let ok = abi_impl::path_remove(slot, path.as_ptr() as *const c_char, path.len());
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn get_any(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let strict = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_bool(a, false),
            _ => false,
        };
        if args.len() < 2 {
            if strict {
                edk::host::report_error("JSON.取值 缺少下标参数");
            }
            write_json_result(ret, ptr::null());
            return;
        }
        let sk = parse_subscript_arg(&args[1]);
        if !sk.valid {
            if strict {
                edk::host::report_error("JSON 下标必须为文本型键名或整数型索引");
            }
            write_json_result(ret, ptr::null());
            return;
        }
        let cur = as_node_const(h);
        if cur.is_null() {
            if strict {
                let msg = if sk.is_index {
                    format!("无法对空 JSON 使用数组下标 [{}]", sk.index_1based)
                } else {
                    format!("无法对空 JSON 使用文本键名 [\"{}\"]", sk.key)
                };
                edk::host::report_error(&msg);
            }
            write_json_result(ret, ptr::null());
            return;
        }
        let node = &*cur;
        if sk.is_index {
            if node.kind != JsonKind::ARRAY {
                if strict {
                    edk::host::report_error("无法对非数组 JSON 节点使用整数下标");
                }
                write_json_result(ret, ptr::null());
                return;
            }
            let Some(idx0) = resolve_1based_index(sk.index_1based, node.arr_val.len()) else {
                if strict {
                    edk::host::report_error(&format!("JSON 数组下标越界: {}", sk.index_1based));
                }
                write_json_result(ret, ptr::null());
                return;
            };
            write_any_result(ret, node.arr_val[idx0].get());
        } else {
            if node.kind != JsonKind::OBJECT {
                if strict {
                    edk::host::report_error("无法对非对象 JSON 节点使用文本键名");
                }
                write_json_result(ret, ptr::null());
                return;
            }
            let Some(&pos) = node.obj_index.get(&sk.key) else {
                if strict {
                    edk::host::report_error(&format!("JSON 对象键不存在: {}", sk.key));
                }
                write_json_result(ret, ptr::null());
                return;
            };
            write_any_result(ret, node.obj_entries[pos].1.get());
        }
    }
}

pub(crate) fn set_any(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let sk = parse_subscript_arg(&args[1]);
        let val = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = json_set_chain_impl(slot, val, &[sk], false);
        value::write_bool(ret, ok);
    }
}

pub(crate) fn get_chain_any(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        if args.len() < 2 {
            edk::host::report_error("JSON 下标引用缺少下标参数");
            write_json_result(ret, ptr::null());
            return;
        }
        let mut cur = as_node_const(extract_handle(&args[0]));
        for arg in &args[1..] {
            let sk = parse_subscript_arg(arg);
            if !sk.valid {
                edk::host::report_error("JSON 下标必须为文本型键名或整数型索引");
                write_json_result(ret, ptr::null());
                return;
            }
            if cur.is_null() {
                let msg = if sk.is_index {
                    format!("无法对空 JSON 使用数组下标 [{}]", sk.index_1based)
                } else {
                    format!("无法对空 JSON 使用文本键名 [\"{}\"]", sk.key)
                };
                edk::host::report_error(&msg);
                write_json_result(ret, ptr::null());
                return;
            }
            let node = &*cur;
            if sk.is_index {
                if node.kind != JsonKind::ARRAY {
                    edk::host::report_error("无法对非数组 JSON 节点使用整数下标");
                    write_json_result(ret, ptr::null());
                    return;
                }
                let Some(idx0) = resolve_1based_index(sk.index_1based, node.arr_val.len()) else {
                    edk::host::report_error(&format!("JSON 数组下标越界: {}", sk.index_1based));
                    write_json_result(ret, ptr::null());
                    return;
                };
                cur = node.arr_val[idx0].get();
            } else {
                if node.kind != JsonKind::OBJECT {
                    edk::host::report_error("无法对非对象 JSON 节点使用文本键名");
                    write_json_result(ret, ptr::null());
                    return;
                }
                let Some(&pos) = node.obj_index.get(&sk.key) else {
                    edk::host::report_error(&format!("JSON 对象键不存在: {}", sk.key));
                    write_json_result(ret, ptr::null());
                    return;
                };
                cur = node.obj_entries[pos].1.get();
            }
        }
        write_any_result(ret, cur);
    }
}

pub(crate) fn set_chain(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 3 {
        edk::host::report_error("JSON 下标赋值缺少参数");
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let val = if value::arg_type(&args[1]) != SDT_NULL {
            node_from_mdata(&args[1])
        } else {
            NodePtr::new_null()
        };
        let mut keys = Vec::with_capacity(args.len() - 2);
        for arg in &args[2..] {
            keys.push(parse_subscript_arg(arg));
        }
        let ok = json_set_chain_impl(slot, val, &keys, true);
        value::write_bool(ret, ok);
    }
}

pub(crate) fn from_struct_unsupported(ret: *mut MDataInf, _args: &[MDataInf]) {
    // 编译器会将 JSON.从结构(struct) 自动降级为内部槽位 741 (_从结构描述)；
    // 若直接经动态反射或旧编译器调用，则提示需要 easycl 编译并返回假。
    set_last_error("JSON.从结构 需要支持零反射结构体描述表的编译器（easycl）编译");
    value::write_bool(ret, false);
}

pub(crate) fn to_struct_unsupported(ret: *mut MDataInf, _args: &[MDataInf]) {
    set_last_error("JSON.到结构 需要支持零反射结构体描述表的编译器（easycl）编译");
    value::write_bool(ret, false);
}

pub(crate) fn from_struct_desc(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 3 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let desc = arg_raw_ptr(&args[1]) as *const ReflectStructDesc;
        let data = arg_raw_ptr(&args[2]) as *const c_void;
        let ok = struct_codec::from_struct_desc(slot, desc, data);
        value::write_bool(ret, ok);
    }
}

pub(crate) fn to_struct_desc(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 3 {
        return;
    }
    unsafe {
        let h = extract_handle(&args[0]);
        let desc = arg_raw_ptr(&args[1]) as *const ReflectStructDesc;
        let data = arg_raw_ptr(&args[2]);
        let ok = struct_codec::to_struct_desc(h, desc, data);
        value::write_bool(ret, ok);
    }
}
