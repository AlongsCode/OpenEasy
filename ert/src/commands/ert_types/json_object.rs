use core::ffi::{c_char, c_void};
use core::ptr;
use crate::runtime::json::{
    abi_impl, add_ref, as_handle, as_node, as_node_const, last_error, serialize, NodePtr,
};
use crate::runtime::value;
use crate::types::json::{
    arg_bin_slice, arg_bool, arg_double, arg_i64, arg_int, arg_text_owned, bytes_sink,
    extract_handle, extract_slot, node_from_mdata, string_sink, write_json_result,
};
use edk::abi::*;

pub(crate) fn ctor(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                *slot = ptr::null_mut();
            }
        }
    }
}

pub(crate) fn copy(_ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() >= 2 {
        unsafe {
            let dst = extract_slot(&args[0]);
            let src = extract_handle(&args[1]);
            if !dst.is_null() {
                *dst = ptr::null_mut();
                if !src.is_null() {
                    add_ref(as_node(src as *mut JsonHandle));
                    *dst = src as *mut JsonHandle;
                }
            }
        }
    }
}

pub(crate) fn dtor(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                abi_impl::release(*slot);
                *slot = ptr::null_mut();
            }
        }
    }
}

pub(crate) fn parse_text(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let text = arg_text_owned(&args[1]);
        let ok = abi_impl::parse(
            slot,
            text.as_ptr() as *const c_char,
            text.len(),
            None,
            ptr::null_mut(),
        );
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn parse_bin(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let bv = arg_bin_slice(&args[1]);
        let ok = abi_impl::parse(
            slot,
            bv.as_ptr() as *const c_char,
            bv.len(),
            None,
            ptr::null_mut(),
        );
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn to_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let indent = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_int(a, 0),
            _ => 0,
        };
        if !serialize(h, indent, |text| value::write_text(ret, text)) {
            value::write_text(ret, "");
        }
    }
}

pub(crate) fn to_bin(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let indent = match args.get(1) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_int(a, 0),
            _ => 0,
        };
        if !serialize(h, indent, |text| value::write_bytes(ret, text.as_bytes())) {
            value::write_bytes(ret, &[]);
        }
    }
}

pub(crate) fn clear(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                abi_impl::set_null(slot);
            }
        }
    }
}

pub(crate) fn get_type(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        value::write_int(ret, abi_impl::kind(h).raw());
    }
}

pub(crate) fn get_count(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        value::write_int(ret, abi_impl::size(h) as i32);
    }
}

pub(crate) fn is_empty(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let k = abi_impl::kind(h);
        let empty = k == JsonKind::NULL
            || ((k == JsonKind::ARRAY || k == JsonKind::OBJECT) && abi_impl::size(h) == 0);
        value::write_bool(ret, empty);
    }
}

pub(crate) fn set_field(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            return;
        }
        let key = arg_text_owned(&args[1]);
        let val = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => node_from_mdata(a),
            _ => NodePtr::new_null(),
        };
        let ok = abi_impl::obj_set(
            slot,
            key.as_ptr() as *const c_char,
            key.len(),
            as_handle(val.get()),
        );
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn get_field(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        write_json_result(ret, child);
    }
}

pub(crate) fn get_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let def = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_text_owned(a),
            _ => String::new(),
        };
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut out = String::new();
        if !child.is_null()
            && abi_impl::get_string(
                child,
                Some(string_sink),
                &mut out as *mut String as *mut c_void,
            ) != 0
        {
            value::write_text(ret, &out);
        } else {
            value::write_text(ret, &def);
        }
    }
}

pub(crate) fn get_int(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let def = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_int(a, 0),
            _ => 0,
        };
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut v = 0i64;
        let res = if !child.is_null() && abi_impl::get_i64(child, &mut v) != 0 {
            v as i32
        } else {
            def
        };
        value::write_int(ret, res);
    }
}

pub(crate) fn get_int64(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let def = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_i64(a, 0),
            _ => 0,
        };
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut v = 0i64;
        let res = if !child.is_null() && abi_impl::get_i64(child, &mut v) != 0 {
            v
        } else {
            def
        };
        value::write_int64(ret, res);
    }
}

pub(crate) fn get_double(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let def = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_double(a, 0.0),
            _ => 0.0,
        };
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut v = 0.0f64;
        let res = if !child.is_null() && abi_impl::get_double(child, &mut v) != 0 {
            v
        } else {
            def
        };
        value::write_double(ret, res);
    }
}

pub(crate) fn get_bool(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let def = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_bool(a, false),
            _ => false,
        };
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut v: Bool = 0;
        let res = if !child.is_null() && abi_impl::get_bool(child, &mut v) != 0 {
            v != 0
        } else {
            def
        };
        value::write_bool(ret, res);
    }
}

pub(crate) fn get_bin(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        let child = abi_impl::obj_get(h, key.as_ptr() as *const c_char, key.len());
        let mut out = Vec::<u8>::new();
        if !child.is_null()
            && abi_impl::get_bytes(
                child,
                Some(bytes_sink),
                &mut out as *mut Vec<u8> as *mut c_void,
            ) != 0
        {
            value::write_bytes(ret, &out);
        } else {
            value::write_bytes(ret, &[]);
        }
    }
}

pub(crate) fn contains(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let h = args.first().map_or(ptr::null(), |a| extract_handle(a));
        let key = args.get(1).map_or_else(String::new, |a| arg_text_owned(a));
        value::write_bool(
            ret,
            abi_impl::obj_has(h, key.as_ptr() as *const c_char, key.len()) != 0,
        );
    }
}

pub(crate) fn remove_field(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        let key = arg_text_owned(&args[1]);
        let ok = abi_impl::obj_remove(slot, key.as_ptr() as *const c_char, key.len());
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn keys(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let n = args
            .first()
            .map_or(ptr::null(), |a| as_node_const(extract_handle(a)));
        let keys: Vec<&str> = if !n.is_null() && (*n).kind == JsonKind::OBJECT {
            (*n).obj_entries.iter().map(|(k, _)| k.as_str()).collect()
        } else {
            Vec::new()
        };
        let ary = edk::host::clone_text_array(&keys);
        value::write_array_raw(ret, SDT_TEXT, ary);
    }
}

pub(crate) fn merge(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_bool(ret, false);
    if args.len() < 2 {
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        let src = extract_handle(&args[1]);
        let overwrite = match args.get(2) {
            Some(a) if value::arg_type(a) != SDT_NULL => arg_bool(a, true),
            _ => true,
        };
        let ok = abi_impl::obj_merge(slot, src, if overwrite { 1 } else { 0 });
        value::write_bool(ret, ok != 0);
    }
}

pub(crate) fn set_object(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                abi_impl::set_empty_object(slot);
            }
        }
    }
}

pub(crate) fn equals(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let a = args.first().map_or(ptr::null(), |x| extract_handle(x));
        let b = args.get(1).map_or(ptr::null(), |x| extract_handle(x));
        value::write_bool(ret, abi_impl::equals(a, b) != 0);
    }
}

pub(crate) fn get_last_error(ret: *mut MDataInf, _args: &[MDataInf]) {
    value::write_text(ret, &last_error());
}
