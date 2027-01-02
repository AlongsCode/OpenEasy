//! 易语言「对象」（`0x00010030`）内存布局及 `MDataInf` 参数/返回值转换辅助。

use core::ffi::c_void;
use core::ptr;

use edk::abi::{MDataInf, SDT_BOOL};

use super::dispatch::ComDispatch;
use super::ffi::{IDispatch, DTP_COM_OBJECT};
use super::ole::{com_add_ref, com_release};
use super::variant::Variant;

/// 匹配 `ert/src/types/com_object.rs` 的 `ComObjData`（x86: 8 字节，x64: 16 字节）。
#[repr(C)]
pub struct EasyComObjData {
    pub unk: *mut c_void,
    pub data: *mut c_void,
}

/// 分配并返回可供易语言「对象」接管的 `EasyComObjData` 指针（自动 `AddRef`）。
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

/// 写入命令返回值 `MDataInf`（`dt_data_type = DTP_COM_OBJECT`）。
pub unsafe fn write_com_object_ret(ret: *mut MDataInf, disp: Option<&ComDispatch>) {
    if ret.is_null() {
        return;
    }
    let mut out = MDataInf::zeroed();
    out.dt_data_type = DTP_COM_OBJECT;
    out.value.compound_data = alloc_easy_com_object(disp).cast();
    *ret = out;
}

/// 临时创建事件回调专用的 `EasyComObjData`（在事件派发结束后立即释放）。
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

/// 安全释放事件回调临时分配的 `EasyComObjData`（兼容 `ert` 与原版 `krnln`）。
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

pub unsafe fn mdata_write_ref_text(arg: &MDataInf, text: &str) {
    if arg.dt_data_type == edk::abi::SDT_NULL {
        return;
    }
    let base_dt = arg.dt_data_type & !edk::abi::DT_IS_VAR;
    if base_dt != edk::abi::SDT_TEXT {
        return;
    }
    let pp = arg.value.pp_text;
    if pp.is_null() {
        return;
    }
    let old = *pp;
    if !old.is_null() {
        edk::host::free(old.cast());
    }
    *pp = edk::host::clone_text(text);
}

#[inline]
pub fn mdata_to_unit_ref(arg: &MDataInf) -> edk::abi::UnitRef {
    unsafe { arg.value.unit }
}

/// 写布尔返回值到 `MDataInf`。
#[inline]
pub unsafe fn write_bool_ret(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut out = MDataInf::zeroed();
        out.dt_data_type = SDT_BOOL;
        out.value.bool_val = if v { 1 } else { 0 };
        *ret = out;
    }
}

/// 写空返回值。
#[inline]
pub unsafe fn write_null_ret(ret: *mut MDataInf) {
    if !ret.is_null() {
        *ret = MDataInf::zeroed();
    }
}

/// 数值类型转 `i32`（用于 `移动表格` 等接收 `_SDT_ALL` 的参数）。
pub unsafe fn mdata_to_i32(arg: &MDataInf) -> Option<i32> {
    use edk::abi::*;
    match arg.dt_data_type {
        SDT_BYTE => Some(arg.value.byte_val as i32),
        SDT_SHORT => Some(arg.value.short_val as i32),
        SDT_INT => Some(arg.value.int_val),
        SDT_INT64 => Some(arg.value.int64_val as i32),
        SDT_FLOAT => Some(arg.value.float_val as i32),
        SDT_DOUBLE => Some(arg.value.double_val as i32),
        _ => None,
    }
}
