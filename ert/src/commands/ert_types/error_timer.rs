use core::ffi::CStr;
use crate::runtime::{timer_rt, value};
use crate::types::timer_obj::{arg_bool, arg_i64, arg_sub_addr, extract_handle, extract_slot};
use edk::abi::*;

pub(crate) fn requires_compiler(ret: *mut MDataInf, _: &[MDataInf]) {
    value::write_null(ret);
    edk::host::report_error("“仅执行分支”需要支持该命令的 easycl 编译器。");
}

pub(crate) fn error_info_is_error(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        value::write_bool(ret, false);
        return;
    };
    let slot = value::copy_slot(a0);
    let ptr = unsafe {
        if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
            *slot.value.pp_compound_data as *const ErrorInfoData
        } else {
            slot.value.compound_data as *const ErrorInfoData
        }
    };
    if ptr.is_null() {
        value::write_bool(ret, false);
        return;
    }
    let data = unsafe { core::ptr::read_unaligned(ptr) };
    value::write_bool(ret, data.code != 0);
}

pub(crate) fn error_info_to_text(ret: *mut MDataInf, args: &[MDataInf]) {
    let Some(a0) = args.first() else {
        value::write_text(ret, "");
        return;
    };
    let slot = value::copy_slot(a0);
    let ptr = unsafe {
        if (slot.dt_data_type & DT_IS_VAR) != 0 && !slot.value.pp_compound_data.is_null() {
            *slot.value.pp_compound_data as *const ErrorInfoData
        } else {
            slot.value.compound_data as *const ErrorInfoData
        }
    };
    if ptr.is_null() {
        value::write_text(ret, "");
        return;
    }
    let data = unsafe { core::ptr::read_unaligned(ptr) };
    let code = data.code;
    if code == 0 {
        value::write_text(ret, "");
        return;
    }
    let msg = if data.msg.is_null() {
        ""
    } else {
        unsafe { CStr::from_ptr(data.msg).to_str().unwrap_or("") }
    };
    let formatted = if msg.is_empty() {
        format!("[{code}]")
    } else {
        format!("[{code}] {msg}")
    };
    value::write_text(ret, &formatted);
}

pub(crate) fn timer_ctor(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                *slot = 0;
            }
        }
    }
}

pub(crate) fn timer_copy(_ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() >= 2 {
        unsafe {
            let dst = extract_slot(&args[0]);
            let src = extract_handle(&args[1]);
            if !dst.is_null() {
                *dst = timer_rt::obj_retain(src);
            }
        }
    }
}

pub(crate) fn timer_dtor(_ret: *mut MDataInf, args: &[MDataInf]) {
    if let Some(a0) = args.first() {
        unsafe {
            let slot = extract_slot(a0);
            if !slot.is_null() {
                let h = *slot;
                *slot = 0;
                timer_rt::obj_release(h);
            }
        }
    }
}

pub(crate) fn timer_start(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 3 {
        value::write_bool(ret, false);
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            value::write_bool(ret, false);
            return;
        }
        let interval_ms = arg_i64(&args[1], 0);
        let cb_addr = arg_sub_addr(&args[2]);
        let background = args.get(3).map(|a| arg_bool(a, false)).unwrap_or(false);
        let ok = timer_rt::obj_start(&mut *slot, interval_ms, cb_addr, false, background);
        value::write_bool(ret, ok);
    }
}

pub(crate) fn timer_start_once(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 3 {
        value::write_bool(ret, false);
        return;
    }
    unsafe {
        let slot = extract_slot(&args[0]);
        if slot.is_null() {
            value::write_bool(ret, false);
            return;
        }
        let delay_ms = arg_i64(&args[1], 0);
        let cb_addr = arg_sub_addr(&args[2]);
        let background = args.get(3).map(|a| arg_bool(a, false)).unwrap_or(false);
        let ok = timer_rt::obj_start(&mut *slot, delay_ms, cb_addr, true, background);
        value::write_bool(ret, ok);
    }
}

pub(crate) fn timer_stop(ret: *mut MDataInf, args: &[MDataInf]) {
    let h = args.first().map(|a| unsafe { extract_handle(a) }).unwrap_or(0);
    value::write_bool(ret, timer_rt::obj_stop(h));
}

pub(crate) fn timer_set_interval(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 2 {
        value::write_bool(ret, false);
        return;
    }
    unsafe {
        let h = extract_handle(&args[0]);
        let ms = arg_i64(&args[1], 0);
        value::write_bool(ret, timer_rt::obj_set_interval(h, ms));
    }
}

pub(crate) fn timer_is_running(ret: *mut MDataInf, args: &[MDataInf]) {
    let h = args.first().map(|a| unsafe { extract_handle(a) }).unwrap_or(0);
    value::write_bool(ret, timer_rt::obj_is_running(h));
}

pub(crate) fn timer_get_interval(ret: *mut MDataInf, args: &[MDataInf]) {
    let h = args.first().map(|a| unsafe { extract_handle(a) }).unwrap_or(0);
    value::write_int(ret, timer_rt::obj_get_interval(h));
}

pub(crate) fn stop_scheduled_task(ret: *mut MDataInf, args: &[MDataInf]) {
    let key = args.first().map(|a| unsafe { arg_sub_addr(a) }).unwrap_or(0);
    value::write_bool(ret, timer_rt::stop_auto_timer_by_key(key));
}

pub(crate) fn set_scheduled_task_interval(ret: *mut MDataInf, args: &[MDataInf]) {
    if args.len() < 2 {
        value::write_bool(ret, false);
        return;
    }
    let key = unsafe { arg_sub_addr(&args[0]) };
    let ms = unsafe { arg_i64(&args[1], 0) };
    value::write_bool(ret, timer_rt::set_auto_timer_interval_by_key(key, ms));
}

// 统一通过单条隐藏命令支持动态 .fne 与静态 _static.lib。
// args[0] = op (SDT_INT):
//   1 = register_auto_timer(interval_ms: i64, flags: i32, thunk_ptr: ptr, key_ptr: ptr) -> SDT_INT64 (timer id)
pub(crate) fn timer_op(ret: *mut MDataInf, args: &[MDataInf]) {
    let op = args.first().map(value::read_i32).unwrap_or(0);
    match op {
        1 => {
            if args.len() < 5 {
                value::write_int64(ret, 0);
                return;
            }
            let interval_ms = unsafe { arg_i64(&args[1], 0) };
            let flags = args.get(2).map(value::read_i32).unwrap_or(0) as u32;
            let thunk_addr = unsafe { arg_sub_addr(&args[3]) };
            let key_addr = unsafe { arg_sub_addr(&args[4]) };
            if interval_ms <= 0 || thunk_addr == 0 {
                value::write_int64(ret, 0);
                return;
            }
            let thunk: unsafe extern "C" fn() -> i32 = unsafe { core::mem::transmute(thunk_addr) };
            let id = timer_rt::register_auto_timer(interval_ms, flags, thunk, key_addr);
            value::write_int64(ret, id as i64);
        }
        _ => value::write_int64(ret, 0),
    }
}
