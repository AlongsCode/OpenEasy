//! 易语言「对象」（`0x00010030`）内存布局及 `MDataInf` 参数/返回值转换辅助。

use core::ffi::c_void;
use core::ptr;

use edk::abi::{MDataInf, SDT_BOOL};

use super::dispatch::ComDispatch;
use super::ffi::{IDispatch, DTP_COM_OBJECT};
use super::ole::{com_add_ref, com_release};
use super::variant::Variant;

#[repr(C)]
pub struct EasyComObjData {
    pub unk: *mut c_void,
    pub data: *mut c_void,
}

pub fn alloc_easy_com_object(disp: Option<&ComDispatch>) -> *mut u8 {
    let raw = edk::host::alloc(core::mem::size_of::<EasyComObjData>()) as *mut EasyComObjData;
    if raw.is_null() {
        return ptr::null_mut();
    }
    let unk = match disp {
        Some(d) => {
            unsafe { com_add_ref(d.as_raw().cast()) };
            d.as_raw() as *mut c_void
        }
        None => ptr::null_mut(),
    };
    unsafe {
        (*raw).unk = unk;
        (*raw).data = ptr::null_mut();
    }
    raw as *mut u8
}

pub unsafe fn write_com_object_ret(ret: *mut MDataInf, disp: Option<&ComDispatch>) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = DTP_COM_OBJECT;
    out.value.compound_data = alloc_easy_com_object(disp).cast();
    *ret = out;
}

pub(super) unsafe fn alloc_event_com_object(disp: *mut IDispatch) -> *mut EasyComObjData {
    let raw = edk::host::alloc(core::mem::size_of::<EasyComObjData>()) as *mut EasyComObjData;
    if raw.is_null() {
        return ptr::null_mut();
    }
    if !disp.is_null() {
        com_add_ref(disp.cast());
    }
    (*raw).unk = disp.cast();
    (*raw).data = ptr::null_mut();
    raw
}

pub(super) unsafe fn free_event_com_object(obj: *mut EasyComObjData) {
    if obj.is_null() {
        return;
    }
    let unk = (*obj).unk;
    (*obj).unk = ptr::null_mut();
    if !unk.is_null() {
        com_release(unk);
    }
    edk::host::free(obj.cast());
}

pub unsafe fn mdata_to_str(arg: &MDataInf) -> String {
    if arg.dt_data_type == edk::abi::SDT_TEXT && !arg.value.text_ptr.is_null() {
        core::ffi::CStr::from_ptr(arg.value.text_ptr)
            .to_string_lossy()
            .into_owned()
    } else {
        String::new()
    }
}

pub unsafe fn mdata_to_variant(arg: &MDataInf) -> Option<Variant> {
    use edk::abi::*;
    match arg.dt_data_type {
        SDT_TEXT => Some(Variant::from_str(&mdata_to_str(arg))),
        SDT_BOOL => Some(Variant::from_bool(arg.value.bool_val != 0)),
        SDT_BYTE => Some(Variant::from_i32(arg.value.byte_val as i32)),
        SDT_SHORT => Some(Variant::from_i32(arg.value.short_val as i32)),
        SDT_INT => Some(Variant::from_i32(arg.value.int_val)),
        SDT_INT64 => Some(Variant::from_f64(arg.value.int64_val as f64)),
        SDT_FLOAT => Some(Variant::from_f32(arg.value.float_val)),
        SDT_DOUBLE | SDT_DATE_TIME => Some(Variant::from_f64(arg.value.double_val)),
        SDT_NULL => Some(Variant::missing()),
        _ => None,
    }
}

#[inline]
pub fn mdata_to_unit_ref(arg: &MDataInf) -> edk::abi::UnitRef {
    unsafe { arg.value.unit }
}

#[inline]
pub unsafe fn write_bool_ret(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BOOL;
        out.value.bool_val = if v { 1 } else { 0 };
        *ret = out;
    }
}

#[inline]
pub unsafe fn write_null_ret(ret: *mut MDataInf) {
    if !ret.is_null() {
        *ret = MDataInf::zeroed();
    }
}

pub unsafe fn arg_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = args.get(idx) else {
        return default;
    };
    use edk::abi::*;
    match a.dt_data_type {
        SDT_NULL => default,
        SDT_BOOL => a.value.bool_val != 0,
        SDT_INT => a.value.int_val != 0,
        SDT_SHORT => a.value.short_val != 0,
        SDT_BYTE => a.value.byte_val != 0,
        _ => default,
    }
}

pub unsafe fn arg_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    use edk::abi::*;
    match a.dt_data_type {
        SDT_NULL => default,
        SDT_INT => a.value.int_val,
        SDT_SHORT => a.value.short_val as i32,
        SDT_BYTE => a.value.byte_val as i32,
        SDT_INT64 => a.value.int64_val as i32,
        SDT_FLOAT => a.value.float_val as i32,
        SDT_DOUBLE => a.value.double_val as i32,
        SDT_BOOL => a.value.bool_val,
        _ => default,
    }
}

pub unsafe fn arg_f32(args: &[MDataInf], idx: usize, default: f32) -> f32 {
    let Some(a) = args.get(idx) else {
        return default;
    };
    use edk::abi::*;
    match a.dt_data_type {
        SDT_NULL => default,
        SDT_FLOAT => a.value.float_val,
        SDT_DOUBLE => a.value.double_val as f32,
        SDT_INT => a.value.int_val as f32,
        SDT_SHORT => a.value.short_val as f32,
        SDT_BYTE => a.value.byte_val as f32,
        SDT_INT64 => a.value.int64_val as f32,
        _ => default,
    }
}

pub unsafe fn arg_str(args: &[MDataInf], idx: usize, default: &str) -> String {
    let Some(a) = args.get(idx) else {
        return default.to_owned();
    };
    if a.dt_data_type == edk::abi::SDT_NULL {
        return default.to_owned();
    }
    mdata_to_str(a)
}
