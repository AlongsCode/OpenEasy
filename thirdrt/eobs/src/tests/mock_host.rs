use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::alloc::{alloc_zeroed, dealloc, Layout};
use std::collections::HashMap;
use std::ffi::CString;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};

use edk::abi::*;
use serde_json::Value;

// ========================================================================
// Mock Host Allocator + Mock JsonVTable
// ========================================================================

static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

#[repr(C)]
pub(super) struct MockJsonNode {
    pub(super) header: JsonHandle,
    pub(super) raw: String,
}

unsafe extern "C" fn mock_json_create_null() -> *mut JsonHandle {
    let b = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw: "null".to_owned(),
    });
    Box::into_raw(b) as *mut JsonHandle
}

unsafe extern "C" fn mock_json_retain(h: *mut JsonHandle) -> *mut JsonHandle {
    if h.is_null() {
        return ptr::null_mut();
    }
    let node = &*(h as *const MockJsonNode);
    let cloned = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw: node.raw.clone(),
    });
    Box::into_raw(cloned) as *mut JsonHandle
}

pub(super) unsafe extern "C" fn mock_json_release(h: *mut JsonHandle) {
    if !h.is_null() {
        drop(Box::from_raw(h as *mut MockJsonNode));
    }
}

unsafe extern "C" fn mock_json_deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
    mock_json_retain(h as *mut JsonHandle)
}

unsafe extern "C" fn mock_json_detach(h: *mut JsonHandle) -> *mut JsonHandle {
    h
}

unsafe extern "C" fn mock_json_kind(_h: *const JsonHandle) -> JsonKind {
    JsonKind::OBJECT
}

unsafe extern "C" fn mock_json_size(_h: *const JsonHandle) -> usize {
    0
}

unsafe extern "C" fn mock_json_equals(_a: *const JsonHandle, _b: *const JsonHandle) -> Bool {
    0
}

pub(super) unsafe extern "C" fn mock_json_parse(
    slot: *mut *mut JsonHandle,
    utf8: *const c_char,
    len: usize,
    _err_cb: Option<PfnJsonSink>,
    _err_ctx: *mut c_void,
) -> Bool {
    if slot.is_null() || utf8.is_null() {
        return 0;
    }
    let s =
        String::from_utf8_lossy(core::slice::from_raw_parts(utf8 as *const u8, len)).into_owned();
    if serde_json::from_str::<Value>(&s).is_err() {
        return 0;
    }
    if !(*slot).is_null() {
        mock_json_release(*slot);
    }
    let node = Box::new(MockJsonNode {
        header: JsonHandle {
            vtable: &MOCK_JSON_VTABLE,
        },
        raw: s,
    });
    *slot = Box::into_raw(node) as *mut JsonHandle;
    1
}

unsafe extern "C" fn mock_json_stringify(
    h: *const JsonHandle,
    _indent: i32,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    if h.is_null() {
        return 0;
    }
    let node = &*(h as *const MockJsonNode);
    if let Some(cb) = out_cb {
        cb(node.raw.as_ptr() as *const c_char, node.raw.len(), out_ctx);
    }
    1
}

unsafe extern "C" fn stub_set_slot(_slot: *mut *mut JsonHandle) {}
unsafe extern "C" fn stub_set_bool(_slot: *mut *mut JsonHandle, _v: Bool) {}
unsafe extern "C" fn stub_set_i64(_slot: *mut *mut JsonHandle, _v: i64) {}
unsafe extern "C" fn stub_set_u64(_slot: *mut *mut JsonHandle, _v: u64) {}
unsafe extern "C" fn stub_set_f64(_slot: *mut *mut JsonHandle, _v: f64) {}
unsafe extern "C" fn stub_set_str(_slot: *mut *mut JsonHandle, _s: *const c_char, _l: usize) {}
unsafe extern "C" fn stub_set_bytes(_slot: *mut *mut JsonHandle, _b: *const Byte, _l: usize) {}
unsafe extern "C" fn stub_get_bool(_h: *const JsonHandle, _o: *mut Bool) -> Bool {
    0
}
unsafe extern "C" fn stub_get_i64(_h: *const JsonHandle, _o: *mut i64) -> Bool {
    0
}
unsafe extern "C" fn stub_get_u64(_h: *const JsonHandle, _o: *mut u64) -> Bool {
    0
}
unsafe extern "C" fn stub_get_f64(_h: *const JsonHandle, _o: *mut f64) -> Bool {
    0
}
unsafe extern "C" fn stub_get_sink(
    _h: *const JsonHandle,
    _cb: Option<PfnJsonSink>,
    _ctx: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn stub_obj_has(_h: *const JsonHandle, _k: *const c_char, _l: usize) -> Bool {
    0
}
unsafe extern "C" fn stub_obj_get(
    _h: *const JsonHandle,
    _k: *const c_char,
    _l: usize,
) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn stub_obj_set(
    _slot: *mut *mut JsonHandle,
    _k: *const c_char,
    _l: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn stub_obj_remove(
    _slot: *mut *mut JsonHandle,
    _k: *const c_char,
    _l: usize,
) -> Bool {
    0
}
unsafe extern "C" fn stub_obj_key_at(
    _h: *const JsonHandle,
    _idx: usize,
    _cb: Option<PfnJsonSink>,
    _ctx: *mut c_void,
) -> Bool {
    0
}
unsafe extern "C" fn stub_obj_val_at(_h: *const JsonHandle, _idx: usize) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn stub_obj_merge(
    _slot: *mut *mut JsonHandle,
    _src: *const JsonHandle,
    _ow: Bool,
) -> Bool {
    0
}
unsafe extern "C" fn stub_arr_get(_h: *const JsonHandle, _idx: usize) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn stub_arr_set(
    _slot: *mut *mut JsonHandle,
    _idx: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn stub_arr_push(_slot: *mut *mut JsonHandle, _v: *const JsonHandle) -> Bool {
    0
}
unsafe extern "C" fn stub_arr_insert(
    _slot: *mut *mut JsonHandle,
    _idx: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn stub_arr_remove(_slot: *mut *mut JsonHandle, _idx: usize) -> Bool {
    0
}
unsafe extern "C" fn stub_path_get(
    _h: *const JsonHandle,
    _p: *const c_char,
    _l: usize,
) -> *const JsonHandle {
    ptr::null()
}
unsafe extern "C" fn stub_path_set(
    _slot: *mut *mut JsonHandle,
    _p: *const c_char,
    _l: usize,
    _v: *const JsonHandle,
) -> Bool {
    0
}
unsafe extern "C" fn stub_path_remove(
    _slot: *mut *mut JsonHandle,
    _p: *const c_char,
    _l: usize,
) -> Bool {
    0
}

static MOCK_JSON_VTABLE: JsonVTable = JsonVTable {
    abi_version: JSON_ABI_VERSION,
    struct_size: size_of::<JsonVTable>() as u32,
    create_null: mock_json_create_null,
    retain: mock_json_retain,
    release: mock_json_release,
    deep_clone: mock_json_deep_clone,
    detach: mock_json_detach,
    kind: mock_json_kind,
    size: mock_json_size,
    equals: mock_json_equals,
    parse: mock_json_parse,
    stringify: mock_json_stringify,
    set_null: stub_set_slot,
    set_bool: stub_set_bool,
    set_i64: stub_set_i64,
    set_u64: stub_set_u64,
    set_double: stub_set_f64,
    set_string: stub_set_str,
    set_bytes: stub_set_bytes,
    set_empty_array: stub_set_slot,
    set_empty_object: stub_set_slot,
    get_bool: stub_get_bool,
    get_i64: stub_get_i64,
    get_u64: stub_get_u64,
    get_double: stub_get_f64,
    get_string: stub_get_sink,
    get_bytes: stub_get_sink,
    obj_has: stub_obj_has,
    obj_get: stub_obj_get,
    obj_set: stub_obj_set,
    obj_remove: stub_obj_remove,
    obj_key_at: stub_obj_key_at,
    obj_val_at: stub_obj_val_at,
    obj_merge: stub_obj_merge,
    arr_get: stub_arr_get,
    arr_set: stub_arr_set,
    arr_push: stub_arr_push,
    arr_insert: stub_arr_insert,
    arr_remove: stub_arr_remove,
    path_get: stub_path_get,
    path_set: stub_path_set,
    path_remove: stub_path_remove,
};

unsafe extern "system" fn mock_notify_sys(
    msg: NotifySys,
    p1: NotifyParam,
    _p2: NotifyParam,
) -> NotifyRet {
    if msg == NotifySys::NAS_GET_JSON_VTABLE {
        return notify_ptr(&MOCK_JSON_VTABLE);
    }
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

pub(super) fn init_mock_host() {
    edk::host::set_notify_sys(Some(mock_notify_sys));
}

pub(super) fn make_null_arg() -> MDataInf {
    MDataInf::zeroed()
}

pub(super) fn make_text_arg(cs: &CString) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_TEXT;
    m.value.text_ptr = cs.as_ptr() as *mut c_char;
    m
}

pub(super) fn make_i32_arg(v: i32) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_INT;
    m.value.int_val = v;
    m
}

pub(super) fn make_f64_arg(v: f64) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_DOUBLE;
    m.value.double_val = v;
    m
}

pub(super) fn make_bool_arg(v: bool) -> MDataInf {
    let mut m = MDataInf::zeroed();
    m.dt_data_type = SDT_BOOL;
    m.value.bool_val = if v { 1 } else { 0 };
    m
}

pub(super) fn take_ret_text(ret: &MDataInf) -> String {
    let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
    let p = unsafe { slot.value.text_ptr };
    if p.is_null() {
        return String::new();
    }
    let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
    edk::host::free(p as *mut c_void);
    s
}

pub(super) fn take_ret_bool(ret: &MDataInf) -> bool {
    let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
    unsafe { slot.value.bool_val != 0 }
}

pub(super) fn take_ret_json(ret: &MDataInf) -> String {
    let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
    let dt = slot.dt_data_type;
    assert_eq!(dt, JSON_DATA_TYPE);
    let box_ptr = unsafe { slot.value.compound_data as *mut JsonBox };
    assert!(!box_ptr.is_null());
    let h = unsafe { (*box_ptr).handle };
    assert!(!h.is_null());
    let node = unsafe { &*(h as *const MockJsonNode) };
    let s = node.raw.clone();
    unsafe { mock_json_release(h) };
    edk::host::free(box_ptr as *mut c_void);
    s
}

pub(super) struct TempDirGuard(PathBuf);

impl TempDirGuard {
    pub(super) fn new(label: &str) -> Self {
        let dir = std::env::temp_dir()
            .join(format!("eobs_test_{}_{}", label, uuid::Uuid::new_v4().simple()));
        fs::create_dir_all(&dir).unwrap();
        Self(dir)
    }

    pub(super) fn path(&self) -> &Path {
        &self.0
    }
}

impl Drop for TempDirGuard {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
