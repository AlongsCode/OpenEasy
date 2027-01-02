use crate::runtime::{pinyin, value};
use edk::abi::*;

pub(crate) fn fn_get_py_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let py = pinyin::get_py(text, idx);
    value::write_text(ret, &py);
}

pub(crate) fn fn_get_sm_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let sm = pinyin::get_sm(text, idx);
    value::write_text(ret, &sm);
}

pub(crate) fn fn_get_ym_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text = value::arg_text(args, 0);
    let idx = value::arg_i32(args, 1, 1);
    let ym = pinyin::get_ym(text, idx);
    value::write_text(ret, &ym);
}

pub(crate) fn fn_comp_py_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let text1 = value::arg_text(args, 0);
    let text2 = value::arg_text(args, 1);
    let fuzzy = value::arg_bool(args, 2, true);
    let prefix = value::arg_bool(args, 3, false);
    value::write_bool(ret, pinyin::comp_py(text1, text2, fuzzy, prefix));
}

pub(crate) fn fn_comp_quick_code_impl(ret: *mut MDataInf, args: &[MDataInf]) {
    let quick = value::arg_text(args, 0);
    let target = value::arg_text(args, 1);
    let fuzzy = value::arg_bool(args, 2, true);
    let mode = if value::is_empty_arg(args, 3) {
        None
    } else {
        Some(value::arg_i32(args, 3, 3))
    };
    value::write_bool(ret, pinyin::comp_quick_code(quick, target, fuzzy, mode));
}
