use core::ffi::CStr;
use crate::runtime::{edb, file_io, file_io::sys, ui_common, value};
use edk::abi::*;

pub(crate) fn save_setting_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 4 {
        value::write_bool(ret, false);
        return;
    }
    let ok = sys::reg_save_setting(
        value::arg_text(args, 0),
        value::arg_text(args, 1),
        value::arg_text(args, 2),
        &args[3],
    );
    value::write_bool(ret, ok);
}

pub(crate) fn save_reg_item_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 3 {
        value::write_bool(ret, false);
        return;
    }
    let ok = sys::reg_save_item(
        value::arg_i32(args, 0, 3),
        value::arg_text(args, 1),
        &args[2],
    );
    value::write_bool(ret, ok);
}

pub(crate) fn input_box_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 4 {
        value::write_bool(ret, false);
        return;
    }
    let prompt = if value::is_empty_arg(args, 0) {
        ""
    } else {
        value::arg_text(args, 0)
    };
    let title = if value::is_empty_arg(args, 1) {
        "请输入："
    } else {
        value::arg_text(args, 1)
    };
    let initial = if value::is_empty_arg(args, 2) {
        ""
    } else {
        value::arg_text(args, 2)
    };
    let mode = value::arg_i32(args, 4, 1).clamp(1, 4);
    let parent = sys::resolve_parent_hwnd(args.get(5));
    let Some(out_text) = sys::input_box(prompt, title, initial, mode, parent) else {
        value::write_bool(ret, false);
        return;
    };
    let dst = &args[3];
    let dt = value::arg_type(dst);
    match dt {
        SDT_TEXT => value::write_byref_text(dst, &out_text),
        SDT_BYTE => value::write_byref_byte(dst, value::parse_text_to_i64(&out_text) as u8),
        SDT_SHORT => value::write_byref_short(dst, value::parse_text_to_i64(&out_text) as i16),
        SDT_INT => value::write_byref_int(dst, value::parse_text_to_i64(&out_text) as i32),
        SDT_INT64 => value::write_byref_int64(dst, value::parse_text_to_i64(&out_text)),
        SDT_FLOAT => value::write_byref_float(dst, value::parse_text_to_f64(&out_text) as f32),
        SDT_DOUBLE => value::write_byref_double(dst, value::parse_text_to_f64(&out_text)),
        SDT_UINT16 => {
            let slot = value::copy_slot(dst);
            unsafe {
                if !slot.value.p_uint16.is_null() {
                    *slot.value.p_uint16 = value::parse_text_to_i64(&out_text) as u16;
                }
            }
        }
        SDT_UINT32 => {
            let slot = value::copy_slot(dst);
            unsafe {
                if !slot.value.p_uint.is_null() {
                    *slot.value.p_uint = value::parse_text_to_i64(&out_text) as u32;
                }
            }
        }
        SDT_UINT64 => {
            let slot = value::copy_slot(dst);
            unsafe {
                if !slot.value.p_uint64.is_null() {
                    *slot.value.p_uint64 = out_text.trim().parse::<u64>().unwrap_or(0);
                }
            }
        }
        _ => {}
    }
    value::write_bool(ret, true);
}

pub(crate) fn msg_box_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let display_text = |arg: &MDataInf| {
        let slot = value::copy_slot(arg);
        if slot.dt_data_type == SDT_TEXT {
            let ptr = unsafe { slot.value.text_ptr };
            if ptr.is_null() {
                return String::new();
            }
            let bytes = unsafe { CStr::from_ptr(ptr) }.to_bytes();
            ui_common::decode_runtime_text(bytes)
        } else {
            file_io::arg_to_text(arg)
        }
    };
    let text = args.first().map(display_text).unwrap_or_default();
    let buttons = value::arg_i32(args, 1, 0);
    let caption = if value::is_empty_arg(args, 2) {
        String::from("信息：")
    } else {
        display_text(&args[2])
    };
    let parent = sys::resolve_parent_hwnd(args.get(3));
    value::write_int(ret, sys::msg_box(&text, buttons, &caption, parent));
}

pub(crate) fn open_many_file_dialog_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    let title = if value::is_empty_arg(args, 0) {
        "请输入欲打开的文件："
    } else {
        value::arg_text(args, 0)
    };
    let filter = if value::is_empty_arg(args, 1) {
        ""
    } else {
        value::arg_text(args, 1)
    };
    let filter_idx = value::arg_i32(args, 2, 0);
    let init_dir = if value::is_empty_arg(args, 3) {
        None
    } else {
        Some(value::arg_text(args, 3))
    };
    let no_change_dir = value::arg_bool(args, 4, false);
    let parent = sys::resolve_parent_hwnd(args.get(5));
    let files =
        sys::open_many_file_dialog(title, filter, filter_idx, init_dir, no_change_dir, parent);
    let ary_ptr = edk::host::clone_text_array(&files);
    value::write_array_raw(ret, SDT_TEXT, ary_ptr);
}

pub(crate) fn edb_edit_cmd(ret: *mut MDataInf, args: &[MDataInf]) {
    value::write_null(ret);
    let title = value::arg_text(args, 0);
    let flags = value::arg_i32(args, 1, 0) as u32;
    let fids = edb::with_workspace(|ws| {
        let Some(db) = ws.cur_db() else {
            ws.set_error(-67);
            return None;
        };
        Some(edb::collect_selected_fields(db, args, 2))
    });
    let Some(fids) = fids else {
        return;
    };
    edb::show_edit_dialog(title, flags, &fids);
    edb::with_workspace(|ws| {
        if let Some(db) = ws.cur_db_mut() {
            db.go_top();
        }
        ws.set_error(0);
    });
}

pub(crate) fn ipt_db_pwd(arg1: edk::ByRef<'_, String>, arg2: Option<i32>) -> bool {
    if let Some(pwd) = edb::show_password_dialog(arg2.unwrap_or(0)) {
        arg1.set(pwd);
        true
    } else {
        false
    }
}
