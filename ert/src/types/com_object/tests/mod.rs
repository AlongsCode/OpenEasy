//! COM Automation、Variant/SafeArray、Picture/Font 与 Win32 槽位单元测试公共夹具。

use core::ffi::{c_char, c_void, CStr};
use std::ffi::CString;

use edk::abi::*;

use crate::types::type_ids::{DTP_COM_OBJECT, DTP_VARIANT};
use crate::types::variant::ffi;

mod automation;
mod media_slots;

#[link(name = "kernel32")]
extern "system" {
    fn GetProcessHeap() -> Handle;
    fn HeapAlloc(h_heap: Handle, dw_flags: u32, dw_bytes: usize) -> *mut c_void;
    fn HeapReAlloc(
        h_heap: Handle,
        dw_flags: u32,
        lp_mem: *mut c_void,
        dw_bytes: usize,
    ) -> *mut c_void;
    fn HeapFree(h_heap: Handle, dw_flags: u32, lp_mem: *mut c_void) -> i32;
}

unsafe extern "system" fn mock_com_heap_notify(
    msg: NotifySys,
    p1: NotifyParam,
    p2: NotifyParam,
) -> NotifyRet {
    crate::types::catch_ffi_panic(0, || {
        const HEAP_ZERO_MEMORY: u32 = 0x0000_0008;
        match msg {
            NotifySys::NRS_MALLOC => {
                HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1.max(1)) as usize as NotifyRet
            }
            NotifySys::NRS_MREALLOC => {
                let p = if p1 == 0 {
                    HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p2.max(1))
                } else {
                    HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, p1 as *mut c_void, p2.max(1))
                };
                p as usize as NotifyRet
            }
            NotifySys::NRS_MFREE => {
                if p1 != 0 {
                    HeapFree(GetProcessHeap(), 0, p1 as *mut c_void);
                }
                1
            }
            _ => 0,
        }
    })
}

struct RestoreNotify(Option<PfnNotifySys>);
impl Drop for RestoreNotify {
    fn drop(&mut self) {
        edk::host::set_notify_sys(self.0);
    }
}

struct ScopedVariant(ffi::EasyVariantStorage);
impl ScopedVariant {
    fn new() -> Self {
        Self(unsafe { core::mem::zeroed() })
    }
}
impl Drop for ScopedVariant {
    fn drop(&mut self) {
        unsafe { ffi::easy_variant_clear(&mut self.0) };
    }
}

fn mk_com_arg(obj: &mut ffi::EasyComObjectStorage) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.compound_data = (obj as *mut ffi::EasyComObjectStorage) as *mut c_void;
    MDataInf {
        value: v,
        dt_data_type: DTP_COM_OBJECT,
    }
}

fn mk_var_arg(var: &mut ffi::EasyVariantStorage) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.compound_data = (var as *mut ffi::EasyVariantStorage) as *mut c_void;
    MDataInf {
        value: v,
        dt_data_type: DTP_VARIANT,
    }
}

fn mk_text(c: &CString) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.text_ptr = c.as_ptr() as *mut c_char;
    MDataInf {
        value: v,
        dt_data_type: SDT_TEXT,
    }
}

fn mk_int(n: i32) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.int_val = n;
    MDataInf {
        value: v,
        dt_data_type: SDT_INT,
    }
}

fn mk_double(d: f64) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.double_val = d;
    MDataInf {
        value: v,
        dt_data_type: SDT_DOUBLE,
    }
}

fn mk_bool(b: bool) -> MDataInf {
    let mut v = MDataValue::zeroed();
    v.bool_val = if b { 1 } else { 0 };
    MDataInf {
        value: v,
        dt_data_type: SDT_BOOL,
    }
}

unsafe fn take_text_ret(r: &MDataInf) -> String {
    if r.value.text_ptr.is_null() {
        return String::new();
    }
    let s = CStr::from_ptr(r.value.text_ptr).to_string_lossy().into_owned();
    edk::host::free(r.value.text_ptr as *mut c_void);
    s
}
