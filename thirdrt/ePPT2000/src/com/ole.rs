//! 动态加载 `ole32.dll` / `oleaut32.dll` 及基础 COM / BSTR 辅助函数。

use core::cell::Cell;
use core::ffi::c_void;
use core::ptr;
use std::sync::OnceLock;

use super::ffi::*;

#[link(name = "kernel32")]
extern "system" {
    fn LoadLibraryW(name: *const u16) -> *mut c_void;
    fn GetProcAddress(module: *mut c_void, proc_name: *const u8) -> *mut c_void;
    fn FormatMessageW(
        flags: u32,
        source: *const c_void,
        msg_id: u32,
        lang_id: u32,
        buf: *mut u16,
        size: u32,
        args: *mut c_void,
    ) -> u32;
}

type FnCoInitializeEx = unsafe extern "system" fn(*mut c_void, u32) -> HRESULT;
type FnCLSIDFromProgID = unsafe extern "system" fn(*const u16, *mut GUID) -> HRESULT;
type FnCoCreateInstance = unsafe extern "system" fn(
    *const GUID,
    *mut c_void,
    u32,
    *const GUID,
    *mut *mut c_void,
) -> HRESULT;
type FnVariantClear = unsafe extern "system" fn(*mut RawVariant) -> HRESULT;
type FnVariantCopy = unsafe extern "system" fn(*mut RawVariant, *const RawVariant) -> HRESULT;
type FnVariantChangeType =
    unsafe extern "system" fn(*mut RawVariant, *const RawVariant, u16, VARTYPE) -> HRESULT;
type FnSysAllocStringLen = unsafe extern "system" fn(*const u16, u32) -> BSTR;
type FnSysFreeString = unsafe extern "system" fn(BSTR);
type FnSysStringLen = unsafe extern "system" fn(BSTR) -> u32;
type FnSafeArrayCreateVector = unsafe extern "system" fn(VARTYPE, i32, u32) -> *mut c_void;
type FnSafeArrayPutElement =
    unsafe extern "system" fn(*mut c_void, *const i32, *const c_void) -> HRESULT;

pub(super) struct OleApi {
    pub(super) co_init_ex: FnCoInitializeEx,
    pub(super) clsid_from_progid: FnCLSIDFromProgID,
    pub(super) co_create_instance: FnCoCreateInstance,
    pub(super) variant_clear: FnVariantClear,
    pub(super) variant_copy: FnVariantCopy,
    pub(super) variant_change_type: FnVariantChangeType,
    pub(super) sys_alloc_string_len: FnSysAllocStringLen,
    pub(super) sys_free_string: FnSysFreeString,
    pub(super) sys_string_len: FnSysStringLen,
    pub(super) sa_create_vector: FnSafeArrayCreateVector,
    pub(super) sa_put_element: FnSafeArrayPutElement,
}

unsafe impl Sync for OleApi {}
unsafe impl Send for OleApi {}

static OLE_API: OnceLock<Option<OleApi>> = OnceLock::new();

pub(super) fn ole_api() -> Option<&'static OleApi> {
    OLE_API
        .get_or_init(|| unsafe {
            let ole32_w = edk::ui::to_wide_nul("ole32.dll");
            let oleaut32_w = edk::ui::to_wide_nul("oleaut32.dll");
            let h_ole32 = LoadLibraryW(ole32_w.as_ptr());
            let h_oleaut = LoadLibraryW(oleaut32_w.as_ptr());
            if h_ole32.is_null() || h_oleaut.is_null() {
                return None;
            }
            macro_rules! sym {
                ($h:expr, $name:literal, $ty:ty) => {{
                    let p = GetProcAddress($h, concat!($name, "\0").as_ptr());
                    if p.is_null() {
                        return None;
                    }
                    core::mem::transmute::<*mut c_void, $ty>(p)
                }};
            }
            Some(OleApi {
                co_init_ex: sym!(h_ole32, "CoInitializeEx", FnCoInitializeEx),
                clsid_from_progid: sym!(h_ole32, "CLSIDFromProgID", FnCLSIDFromProgID),
                co_create_instance: sym!(h_ole32, "CoCreateInstance", FnCoCreateInstance),
                variant_clear: sym!(h_oleaut, "VariantClear", FnVariantClear),
                variant_copy: sym!(h_oleaut, "VariantCopy", FnVariantCopy),
                variant_change_type: sym!(h_oleaut, "VariantChangeType", FnVariantChangeType),
                sys_alloc_string_len: sym!(h_oleaut, "SysAllocStringLen", FnSysAllocStringLen),
                sys_free_string: sym!(h_oleaut, "SysFreeString", FnSysFreeString),
                sys_string_len: sym!(h_oleaut, "SysStringLen", FnSysStringLen),
                sa_create_vector: sym!(h_oleaut, "SafeArrayCreateVector", FnSafeArrayCreateVector),
                sa_put_element: sym!(h_oleaut, "SafeArrayPutElement", FnSafeArrayPutElement),
            })
        })
        .as_ref()
}

thread_local! {
    static COM_INIT_DONE: Cell<bool> = const { Cell::new(false) };
}

pub fn ensure_com_initialized() {
    COM_INIT_DONE.with(|done| {
        if done.get() {
            return;
        }
        if let Some(api) = ole_api() {
            let hr = unsafe { (api.co_init_ex)(ptr::null_mut(), COINIT_APARTMENTTHREADED) };
            if hr == S_OK || hr == S_FALSE || hr == RPC_E_CHANGED_MODE {
                done.set(true);
            }
        }
    });
}

pub fn format_hresult(hr: HRESULT) -> String {
    const FORMAT_MESSAGE_FROM_SYSTEM: u32 = 0x0000_1000;
    const FORMAT_MESSAGE_IGNORE_INSERTS: u32 = 0x0000_0200;
    let mut buf = [0u16; 512];
    let n = unsafe {
        FormatMessageW(
            FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            ptr::null(),
            hr as u32,
            0,
            buf.as_mut_ptr(),
            buf.len() as u32,
            ptr::null_mut(),
        )
    };
    if n > 0 {
        String::from_utf16_lossy(&buf[..n as usize]).trim().to_owned()
    } else {
        format!("COM错误(0x{:08X})", hr as u32)
    }
}

pub fn alloc_bstr(s: &str) -> BSTR {
    let Some(api) = ole_api() else {
        return ptr::null_mut();
    };
    let utf16: Vec<u16> = s.encode_utf16().collect();
    unsafe { (api.sys_alloc_string_len)(utf16.as_ptr(), utf16.len() as u32) }
}

pub unsafe fn bstr_to_string(bstr: BSTR) -> String {
    if bstr.is_null() {
        return String::new();
    }
    let Some(api) = ole_api() else {
        return String::new();
    };
    let len = (api.sys_string_len)(bstr) as usize;
    let slice = core::slice::from_raw_parts(bstr, len);
    String::from_utf16_lossy(slice)
}

pub unsafe fn free_bstr(bstr: BSTR) {
    if !bstr.is_null() {
        if let Some(api) = ole_api() {
            (api.sys_free_string)(bstr);
        }
    }
}

#[inline]
pub unsafe fn com_add_ref(ptr: *mut c_void) -> u32 {
    if ptr.is_null() {
        return 0;
    }
    let unk = ptr as *mut IUnknown;
    ((*(*unk).vtbl).AddRef)(ptr)
}

#[inline]
pub unsafe fn com_release(ptr: *mut c_void) -> u32 {
    if ptr.is_null() {
        return 0;
    }
    let unk = ptr as *mut IUnknown;
    ((*(*unk).vtbl).Release)(ptr)
}
