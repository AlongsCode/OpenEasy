use core::ffi::c_char;
use core::ptr;
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

use edk::abi::*;

mod reflect_order_roundtrip;
mod reflect_wire_types;
mod wire_and_abi;

static TEST_HOST_LOCK: Mutex<()> = Mutex::new(());
static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

unsafe extern "system" fn mock_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    _p2: NotifyParam,
) -> NotifyRet {
    let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
    if msg == NotifySys::NRS_MALLOC {
        let sz = p1.max(1);
        let layout = Layout::from_size_align(sz, 8).unwrap();
        let ptr = alloc_zeroed(layout);
        if !ptr.is_null() {
            heap.lock().unwrap().insert(ptr as usize, layout);
        }
        return ptr as NotifyRet;
    }
    if msg == NotifySys::NRS_MFREE {
        if let Some(layout) = heap.lock().unwrap().remove(&p1) {
            dealloc(p1 as *mut u8, layout);
        }
        return 1;
    }
    0
}

pub(super) fn setup_mock_host() -> std::sync::MutexGuard<'static, ()> {
    let guard = TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));
    guard
}

pub(super) fn make_int(v: i32) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_INT;
    a.value.int_val = v;
    a
}

pub(super) fn make_i64(v: i64) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_INT64;
    a.value.int64_val = v;
    a
}

pub(super) fn make_f32(v: f32) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_FLOAT;
    a.value.float_val = v;
    a
}

pub(super) fn make_f64(v: f64) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_DOUBLE;
    a.value.double_val = v;
    a
}

pub(super) fn make_bool(v: bool) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_BOOL;
    a.value.bool_val = if v { 1 } else { 0 };
    a
}

pub(super) fn make_text(nul_bytes: &[u8]) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_TEXT;
    a.value.text_ptr = nul_bytes.as_ptr() as *mut c_char;
    a
}

pub(super) fn make_bin(bin_ptr: *mut u8) -> MDataInf {
    let mut a = MDataInf::zeroed();
    a.dt_data_type = SDT_BIN;
    a.value.bin_ptr = bin_ptr;
    a
}

#[allow(clippy::too_many_arguments)]
pub(super) fn make_field(
    name: &'static core::ffi::CStr,
    offset: usize,
    elem_size: usize,
    flags: u32,
    type_kind: u8,
    array_dims: u8,
    sub_desc: *const ReflectStructDesc,
    attrs: &[ReflectAttrKv],
) -> ReflectFieldDesc {
    ReflectFieldDesc {
        name_utf8: name.as_ptr(),
        json_name_utf8: name.as_ptr(),
        sub_desc,
        offset: offset as u32,
        elem_size: elem_size as u32,
        flags,
        type_kind,
        array_dims,
        reserved: 0,
        attrs: if attrs.is_empty() {
            ptr::null()
        } else {
            attrs.as_ptr()
        },
        attr_count: attrs.len() as u32,
        reserved2: 0,
    }
}
