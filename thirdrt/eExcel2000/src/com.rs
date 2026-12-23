//! Win32 COM Automation 封装（动态加载 ole32/oleaut32，兼容 Office 与 WPS）。

#![allow(non_snake_case, non_camel_case_types, dead_code)]

use core::cell::Cell;
use core::ffi::c_void;
use core::ptr;
use core::sync::atomic::{AtomicU32, Ordering};
use std::sync::OnceLock;

use edk::abi::{
    EventArgValueFlag, EventNotify2, MDataInf, SDT_BOOL, SDT_NULL,
};

// ============================================================================
// 1. 基础 Win32 / COM 类型与常量
// ============================================================================

pub type HRESULT = i32;
pub type DISPID = i32;
pub type LCID = u32;
pub type VARTYPE = u16;
pub type VARIANT_BOOL = i16;
pub type BSTR = *mut u16;

pub const S_OK: HRESULT = 0;
pub const S_FALSE: HRESULT = 1;
pub const E_NOTIMPL: HRESULT = 0x8000_4001u32 as i32;
pub const E_NOINTERFACE: HRESULT = 0x8000_4002u32 as i32;
pub const E_POINTER: HRESULT = 0x8000_4003u32 as i32;
pub const E_FAIL: HRESULT = 0x8000_4005u32 as i32;
pub const E_INVALIDARG: HRESULT = 0x8007_0057u32 as i32;
pub const DISP_E_MEMBERNOTFOUND: HRESULT = 0x8002_0003u32 as i32;
pub const DISP_E_PARAMNOTFOUND: HRESULT = 0x8002_0004u32 as i32;
pub const CO_E_CLASSSTRING: HRESULT = 0x8004_01F3u32 as i32;
pub const RPC_E_CHANGED_MODE: HRESULT = 0x8001_0106u32 as i32;

pub const COINIT_APARTMENTTHREADED: u32 = 0x2;
pub const CLSCTX_INPROC_SERVER: u32 = 0x1;
pub const CLSCTX_LOCAL_SERVER: u32 = 0x4;
pub const CLSCTX_ALL_AUTOMATION: u32 = CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER;

pub const LOCALE_USER_DEFAULT: LCID = 0x0400;
pub const DISPID_PROPERTYPUT: DISPID = -3;

pub const DISPATCH_METHOD: u16 = 0x1;
pub const DISPATCH_PROPERTYGET: u16 = 0x2;
pub const DISPATCH_PROPERTYPUT: u16 = 0x4;
pub const DISPATCH_PROPERTYPUTREF: u16 = 0x8;

pub const VT_EMPTY: VARTYPE = 0;
pub const VT_NULL: VARTYPE = 1;
pub const VT_I2: VARTYPE = 2;
pub const VT_I4: VARTYPE = 3;
pub const VT_R4: VARTYPE = 4;
pub const VT_R8: VARTYPE = 5;
pub const VT_CY: VARTYPE = 6;
pub const VT_DATE: VARTYPE = 7;
pub const VT_BSTR: VARTYPE = 8;
pub const VT_DISPATCH: VARTYPE = 9;
pub const VT_ERROR: VARTYPE = 10;
pub const VT_BOOL: VARTYPE = 11;
pub const VT_VARIANT: VARTYPE = 12;
pub const VT_UNKNOWN: VARTYPE = 13;
pub const VT_I1: VARTYPE = 16;
pub const VT_UI1: VARTYPE = 17;
pub const VT_UI2: VARTYPE = 18;
pub const VT_UI4: VARTYPE = 19;
pub const VT_I8: VARTYPE = 20;
pub const VT_UI8: VARTYPE = 21;
pub const VT_INT: VARTYPE = 22;
pub const VT_UINT: VARTYPE = 23;
pub const VT_BYREF: VARTYPE = 0x4000;

pub const DTP_COM_OBJECT: u32 = 0x0001_0030;

#[repr(C)]
#[derive(Copy, Clone, PartialEq, Eq, Debug)]
pub struct GUID {
    pub data1: u32,
    pub data2: u16,
    pub data3: u16,
    pub data4: [u8; 8],
}

pub const IID_NULL: GUID = GUID {
    data1: 0,
    data2: 0,
    data3: 0,
    data4: [0; 8],
};

pub const IID_IUNKNOWN: GUID = GUID {
    data1: 0x0000_0000,
    data2: 0x0000,
    data3: 0x0000,
    data4: [0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46],
};

pub const IID_IDISPATCH: GUID = GUID {
    data1: 0x0002_0400,
    data2: 0x0000,
    data3: 0x0000,
    data4: [0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46],
};

pub const IID_ICONNECTIONPOINTCONTAINER: GUID = GUID {
    data1: 0xB196_B284,
    data2: 0xBAB4,
    data3: 0x101A,
    data4: [0xB6, 0x9C, 0x00, 0xAA, 0x00, 0x34, 0x1D, 0x07],
};

/// Excel AppEvents (`{00024413-0000-0000-C000-000000000046}`)
pub const IID_EXCEL_APP_EVENTS: GUID = GUID {
    data1: 0x0002_4413,
    data2: 0x0000,
    data3: 0x0000,
    data4: [0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46],
};

// ============================================================================
// 2. COM 接口 VTable 定义
// ============================================================================

#[repr(C)]
pub struct IUnknownVtbl {
    pub QueryInterface:
        unsafe extern "system" fn(*mut c_void, *const GUID, *mut *mut c_void) -> HRESULT,
    pub AddRef: unsafe extern "system" fn(*mut c_void) -> u32,
    pub Release: unsafe extern "system" fn(*mut c_void) -> u32,
}

#[repr(C)]
pub struct IUnknown {
    pub vtbl: *const IUnknownVtbl,
}

#[repr(C)]
pub struct IDispatchVtbl {
    pub base: IUnknownVtbl,
    pub GetTypeInfoCount: unsafe extern "system" fn(*mut c_void, *mut u32) -> HRESULT,
    pub GetTypeInfo:
        unsafe extern "system" fn(*mut c_void, u32, LCID, *mut *mut c_void) -> HRESULT,
    pub GetIDsOfNames: unsafe extern "system" fn(
        *mut c_void,
        *const GUID,
        *mut *mut u16,
        u32,
        LCID,
        *mut DISPID,
    ) -> HRESULT,
    pub Invoke: unsafe extern "system" fn(
        *mut c_void,
        DISPID,
        *const GUID,
        LCID,
        u16,
        *mut DISPPARAMS,
        *mut RawVariant,
        *mut EXCEPINFO,
        *mut u32,
    ) -> HRESULT,
}

#[repr(C)]
pub struct IDispatch {
    pub vtbl: *const IDispatchVtbl,
}

#[repr(C)]
pub struct IConnectionPointContainerVtbl {
    pub base: IUnknownVtbl,
    pub EnumConnectionPoints:
        unsafe extern "system" fn(*mut c_void, *mut *mut c_void) -> HRESULT,
    pub FindConnectionPoint:
        unsafe extern "system" fn(*mut c_void, *const GUID, *mut *mut IConnectionPoint) -> HRESULT,
}

#[repr(C)]
pub struct IConnectionPointContainer {
    pub vtbl: *const IConnectionPointContainerVtbl,
}

#[repr(C)]
pub struct IConnectionPointVtbl {
    pub base: IUnknownVtbl,
    pub GetConnectionInterface: unsafe extern "system" fn(*mut c_void, *mut GUID) -> HRESULT,
    pub GetConnectionPointContainer:
        unsafe extern "system" fn(*mut c_void, *mut *mut c_void) -> HRESULT,
    pub Advise: unsafe extern "system" fn(*mut c_void, *mut c_void, *mut u32) -> HRESULT,
    pub Unadvise: unsafe extern "system" fn(*mut c_void, u32) -> HRESULT,
    pub EnumConnections: unsafe extern "system" fn(*mut c_void, *mut *mut c_void) -> HRESULT,
}

#[repr(C)]
pub struct IConnectionPoint {
    pub vtbl: *const IConnectionPointVtbl,
}

#[repr(C)]
pub struct DISPPARAMS {
    pub rgvarg: *mut RawVariant,
    pub rgdispidNamedArgs: *mut DISPID,
    pub cArgs: u32,
    pub cNamedArgs: u32,
}

#[repr(C)]
pub struct EXCEPINFO {
    pub wCode: u16,
    pub wReserved: u16,
    pub bstrSource: BSTR,
    pub bstrDescription: BSTR,
    pub bstrHelpFile: BSTR,
    pub dwHelpContext: u32,
    pub pvReserved: *mut c_void,
    pub pfnDeferredFillIn: *mut c_void,
    pub scode: HRESULT,
}

impl Default for EXCEPINFO {
    fn default() -> Self {
        Self {
            wCode: 0,
            wReserved: 0,
            bstrSource: ptr::null_mut(),
            bstrDescription: ptr::null_mut(),
            bstrHelpFile: ptr::null_mut(),
            dwHelpContext: 0,
            pvReserved: ptr::null_mut(),
            pfnDeferredFillIn: ptr::null_mut(),
            scode: 0,
        }
    }
}

/// 精确匹配 Windows `VARIANT` ABI（x86: 16 字节，x64: 24 字节）。
#[repr(C)]
#[derive(Copy, Clone)]
pub union VariantData {
    pub i8_val: i8,
    pub u8_val: u8,
    pub i16_val: i16,
    pub u16_val: u16,
    pub i32_val: i32,
    pub u32_val: u32,
    pub i64_val: i64,
    pub u64_val: u64,
    pub f32_val: f32,
    pub f64_val: f64,
    pub bool_val: VARIANT_BOOL,
    pub scode: HRESULT,
    pub bstr_val: BSTR,
    pub disp_val: *mut IDispatch,
    pub unk_val: *mut IUnknown,
    pub ptr_val: *mut c_void,
    pub byref_bool: *mut VARIANT_BOOL,
    pub byref_disp: *mut *mut IDispatch,
    pub byref_var: *mut RawVariant,
    pub raw: [usize; 2],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct RawVariant {
    pub vt: VARTYPE,
    pub wReserved1: u16,
    pub wReserved2: u16,
    pub wReserved3: u16,
    pub data: VariantData,
}

const _: () = {
    #[cfg(target_pointer_width = "32")]
    assert!(core::mem::size_of::<RawVariant>() == 16);
    #[cfg(target_pointer_width = "64")]
    assert!(core::mem::size_of::<RawVariant>() == 24);
};

impl RawVariant {
    #[inline]
    pub const fn empty() -> Self {
        Self {
            vt: VT_EMPTY,
            wReserved1: 0,
            wReserved2: 0,
            wReserved3: 0,
            data: VariantData { raw: [0, 0] },
        }
    }
}

// ============================================================================
// 3. 动态加载 ole32.dll / oleaut32.dll（无额外静态链接依赖）
// ============================================================================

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
type FnVariantInit = unsafe extern "system" fn(*mut RawVariant);
type FnVariantClear = unsafe extern "system" fn(*mut RawVariant) -> HRESULT;
type FnVariantCopy = unsafe extern "system" fn(*mut RawVariant, *const RawVariant) -> HRESULT;
type FnVariantCopyInd = unsafe extern "system" fn(*mut RawVariant, *const RawVariant) -> HRESULT;
type FnVariantChangeType =
    unsafe extern "system" fn(*mut RawVariant, *const RawVariant, u16, VARTYPE) -> HRESULT;
type FnSysAllocStringLen = unsafe extern "system" fn(*const u16, u32) -> BSTR;
type FnSysFreeString = unsafe extern "system" fn(BSTR);
type FnSysStringLen = unsafe extern "system" fn(BSTR) -> u32;

struct OleApi {
    co_init_ex: FnCoInitializeEx,
    clsid_from_progid: FnCLSIDFromProgID,
    co_create_instance: FnCoCreateInstance,
    variant_init: FnVariantInit,
    variant_clear: FnVariantClear,
    variant_copy: FnVariantCopy,
    variant_copy_ind: FnVariantCopyInd,
    variant_change_type: FnVariantChangeType,
    sys_alloc_string_len: FnSysAllocStringLen,
    sys_free_string: FnSysFreeString,
    sys_string_len: FnSysStringLen,
}

unsafe impl Sync for OleApi {}
unsafe impl Send for OleApi {}

static OLE_API: OnceLock<Option<OleApi>> = OnceLock::new();

fn ole_api() -> Option<&'static OleApi> {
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
                variant_init: sym!(h_oleaut, "VariantInit", FnVariantInit),
                variant_clear: sym!(h_oleaut, "VariantClear", FnVariantClear),
                variant_copy: sym!(h_oleaut, "VariantCopy", FnVariantCopy),
                variant_copy_ind: sym!(h_oleaut, "VariantCopyInd", FnVariantCopyInd),
                variant_change_type: sym!(h_oleaut, "VariantChangeType", FnVariantChangeType),
                sys_alloc_string_len: sym!(h_oleaut, "SysAllocStringLen", FnSysAllocStringLen),
                sys_free_string: sym!(h_oleaut, "SysFreeString", FnSysFreeString),
                sys_string_len: sym!(h_oleaut, "SysStringLen", FnSysStringLen),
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
        let s = String::from_utf16_lossy(&buf[..n as usize]);
        s.trim().to_owned()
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

// ============================================================================
// 4. RAII Variant 封装
// ============================================================================

pub struct Variant {
    raw: RawVariant,
}

impl Variant {
    #[inline]
    pub fn empty() -> Self {
        Self {
            raw: RawVariant::empty(),
        }
    }

    #[inline]
    pub fn missing() -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_ERROR;
        raw.data.scode = DISP_E_PARAMNOTFOUND;
        Self { raw }
    }

    #[inline]
    pub fn from_bool(v: bool) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_BOOL;
        raw.data.bool_val = if v { -1 } else { 0 };
        Self { raw }
    }

    #[inline]
    pub fn from_i32(v: i32) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_I4;
        raw.data.i32_val = v;
        Self { raw }
    }

    #[inline]
    pub fn from_i16(v: i16) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_I2;
        raw.data.i16_val = v;
        Self { raw }
    }

    #[inline]
    pub fn from_f32(v: f32) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_R4;
        raw.data.f32_val = v;
        Self { raw }
    }

    #[inline]
    pub fn from_f64(v: f64) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_R8;
        raw.data.f64_val = v;
        Self { raw }
    }

    #[inline]
    pub fn from_str(s: &str) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_BSTR;
        raw.data.bstr_val = alloc_bstr(s);
        Self { raw }
    }

    #[inline]
    pub fn from_dispatch(disp: &ComDispatch) -> Self {
        let mut raw = RawVariant::empty();
        raw.vt = VT_DISPATCH;
        unsafe {
            com_add_ref(disp.as_raw().cast());
        }
        raw.data.disp_val = disp.as_raw();
        Self { raw }
    }

    #[inline]
    pub fn from_raw_owned(raw: RawVariant) -> Self {
        Self { raw }
    }

    #[inline]
    pub fn as_raw(&self) -> &RawVariant {
        &self.raw
    }

    #[inline]
    pub fn vt(&self) -> VARTYPE {
        self.raw.vt
    }

    pub fn to_bool(&self) -> bool {
        unsafe {
            match self.raw.vt {
                VT_BOOL => self.raw.data.bool_val != 0,
                VT_I2 => self.raw.data.i16_val != 0,
                VT_I4 | VT_INT => self.raw.data.i32_val != 0,
                VT_UI1 => self.raw.data.u8_val != 0,
                VT_I1 => self.raw.data.i8_val != 0,
                VT_R8 => self.raw.data.f64_val != 0.0,
                VT_R4 => self.raw.data.f32_val != 0.0,
                VT_EMPTY | VT_NULL => false,
                _ => {
                    if let Some(api) = ole_api() {
                        let mut dst = RawVariant::empty();
                        if (api.variant_change_type)(&mut dst, &self.raw, 0, VT_BOOL) == S_OK {
                            let b = dst.data.bool_val != 0;
                            let _ = (api.variant_clear)(&mut dst);
                            return b;
                        }
                    }
                    false
                }
            }
        }
    }

    pub fn to_i32(&self) -> i32 {
        unsafe {
            match self.raw.vt {
                VT_I4 | VT_INT => self.raw.data.i32_val,
                VT_I2 => self.raw.data.i16_val as i32,
                VT_UI2 => self.raw.data.u16_val as i32,
                VT_UI4 | VT_UINT => self.raw.data.u32_val as i32,
                VT_I1 => self.raw.data.i8_val as i32,
                VT_UI1 => self.raw.data.u8_val as i32,
                VT_I8 => self.raw.data.i64_val as i32,
                VT_UI8 => self.raw.data.u64_val as i32,
                VT_R4 => self.raw.data.f32_val as i32,
                VT_R8 => self.raw.data.f64_val as i32,
                VT_BOOL => {
                    if self.raw.data.bool_val != 0 {
                        1
                    } else {
                        0
                    }
                }
                VT_EMPTY | VT_NULL => 0,
                _ => {
                    if let Some(api) = ole_api() {
                        let mut dst = RawVariant::empty();
                        if (api.variant_change_type)(&mut dst, &self.raw, 0, VT_I4) == S_OK {
                            let v = dst.data.i32_val;
                            let _ = (api.variant_clear)(&mut dst);
                            return v;
                        }
                    }
                    0
                }
            }
        }
    }

    pub fn to_f64(&self) -> f64 {
        unsafe {
            match self.raw.vt {
                VT_R8 | VT_DATE => self.raw.data.f64_val,
                VT_R4 => self.raw.data.f32_val as f64,
                VT_I4 | VT_INT => self.raw.data.i32_val as f64,
                VT_I2 => self.raw.data.i16_val as f64,
                VT_UI2 => self.raw.data.u16_val as f64,
                VT_UI4 | VT_UINT => self.raw.data.u32_val as f64,
                VT_I8 => self.raw.data.i64_val as f64,
                VT_UI8 => self.raw.data.u64_val as f64,
                VT_UI1 => self.raw.data.u8_val as f64,
                VT_I1 => self.raw.data.i8_val as f64,
                VT_EMPTY | VT_NULL => 0.0,
                _ => {
                    if let Some(api) = ole_api() {
                        let mut dst = RawVariant::empty();
                        if (api.variant_change_type)(&mut dst, &self.raw, 0, VT_R8) == S_OK {
                            let v = dst.data.f64_val;
                            let _ = (api.variant_clear)(&mut dst);
                            return v;
                        }
                    }
                    0.0
                }
            }
        }
    }

    pub fn to_string_lossy(&self) -> String {
        unsafe {
            match self.raw.vt {
                VT_EMPTY | VT_NULL => String::new(),
                VT_BSTR => bstr_to_string(self.raw.data.bstr_val),
                _ => {
                    if let Some(api) = ole_api() {
                        let mut dst = RawVariant::empty();
                        if (api.variant_change_type)(&mut dst, &self.raw, 0, VT_BSTR) == S_OK {
                            let s = bstr_to_string(dst.data.bstr_val);
                            let _ = (api.variant_clear)(&mut dst);
                            return s;
                        }
                    }
                    String::new()
                }
            }
        }
    }

    pub fn to_dispatch(&self) -> Option<ComDispatch> {
        unsafe {
            if self.raw.vt == VT_DISPATCH && !self.raw.data.disp_val.is_null() {
                ComDispatch::from_raw_addref(self.raw.data.disp_val)
            } else if self.raw.vt == VT_UNKNOWN && !self.raw.data.unk_val.is_null() {
                let unk = self.raw.data.unk_val;
                let mut disp: *mut c_void = ptr::null_mut();
                if ((*(*unk).vtbl).QueryInterface)(unk.cast(), &IID_IDISPATCH, &mut disp) == S_OK
                    && !disp.is_null()
                {
                    ComDispatch::from_raw_owned(disp as *mut IDispatch)
                } else {
                    None
                }
            } else {
                None
            }
        }
    }
}

impl Clone for Variant {
    fn clone(&self) -> Self {
        let mut dst = RawVariant::empty();
        if let Some(api) = ole_api() {
            unsafe {
                let _ = (api.variant_copy)(&mut dst, &self.raw);
            }
        }
        Self { raw: dst }
    }
}

impl Drop for Variant {
    fn drop(&mut self) {
        if let Some(api) = ole_api() {
            unsafe {
                let _ = (api.variant_clear)(&mut self.raw);
            }
        }
    }
}

// ============================================================================
// 5. RAII ComDispatch（IDispatch 智能指针）
// ============================================================================

pub struct ComDispatch {
    ptr: *mut IDispatch,
}

impl ComDispatch {
    #[inline]
    pub unsafe fn from_raw_owned(ptr: *mut IDispatch) -> Option<Self> {
        if ptr.is_null() {
            None
        } else {
            Some(Self { ptr })
        }
    }

    #[inline]
    pub unsafe fn from_raw_addref(ptr: *mut IDispatch) -> Option<Self> {
        if ptr.is_null() {
            None
        } else {
            com_add_ref(ptr.cast());
            Some(Self { ptr })
        }
    }

    #[inline]
    pub fn as_raw(&self) -> *mut IDispatch {
        self.ptr
    }

    /// 依次尝试多个 ProgID 创建自动化对象（例如 Excel 优先，失败后自动回退 WPS ET）。
    pub fn create_from_progids(prog_ids: &[&str]) -> Result<Self, (HRESULT, String)> {
        ensure_com_initialized();
        let Some(api) = ole_api() else {
            return Err((E_FAIL, "无法加载 ole32.dll / oleaut32.dll".to_owned()));
        };

        let mut last_hr = CO_E_CLASSSTRING;
        let mut last_err = String::new();

        for &prog_id in prog_ids {
            let wide = edk::ui::to_wide_nul(prog_id);
            let mut clsid = IID_NULL;
            let hr = unsafe { (api.clsid_from_progid)(wide.as_ptr(), &mut clsid) };
            if hr != S_OK {
                last_hr = hr;
                if last_err.is_empty() {
                    let mut msg = format_hresult(hr);
                    if hr == CO_E_CLASSSTRING {
                        msg.push_str(&format!(
                            "(可能没有正确安装Office/WPS，无法创建对象\"{}\")",
                            prog_id
                        ));
                    }
                    last_err = msg;
                }
                continue;
            }
            let mut disp: *mut c_void = ptr::null_mut();
            let hr = unsafe {
                (api.co_create_instance)(
                    &clsid,
                    ptr::null_mut(),
                    CLSCTX_ALL_AUTOMATION,
                    &IID_IDISPATCH,
                    &mut disp,
                )
            };
            if hr == S_OK && !disp.is_null() {
                return Ok(Self {
                    ptr: disp as *mut IDispatch,
                });
            }
            last_hr = hr;
            last_err = format!("{} (ProgID={})", format_hresult(hr), prog_id);
        }

        Err((last_hr, last_err))
    }

    pub fn invoke_raw(
        &self,
        dispid: DISPID,
        flags: u16,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        let mut rgvarg: Vec<RawVariant> = args.iter().rev().map(|v| v.raw).collect();
        let mut dispid_put = DISPID_PROPERTYPUT;
        let is_put = (flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;

        let mut params = DISPPARAMS {
            rgvarg: if rgvarg.is_empty() {
                ptr::null_mut()
            } else {
                rgvarg.as_mut_ptr()
            },
            rgdispidNamedArgs: if is_put {
                &mut dispid_put
            } else {
                ptr::null_mut()
            },
            cArgs: rgvarg.len() as u32,
            cNamedArgs: if is_put { 1 } else { 0 },
        };

        let mut result = RawVariant::empty();
        let mut excep = EXCEPINFO::default();
        let mut arg_err: u32 = 0;

        let want_result = !is_put;
        let hr = unsafe {
            ((*(*self.ptr).vtbl).Invoke)(
                self.ptr.cast(),
                dispid,
                &IID_NULL,
                LOCALE_USER_DEFAULT,
                flags,
                &mut params,
                if want_result {
                    &mut result
                } else {
                    ptr::null_mut()
                },
                &mut excep,
                &mut arg_err,
            )
        };

        if hr == S_OK {
            Ok(Variant::from_raw_owned(result))
        } else {
            let mut msg = String::new();
            unsafe {
                if !excep.bstrSource.is_null() {
                    msg.push_str(&bstr_to_string(excep.bstrSource));
                    free_bstr(excep.bstrSource);
                }
                if !excep.bstrDescription.is_null() {
                    if !msg.is_empty() {
                        msg.push_str(" - ");
                    }
                    msg.push_str(&bstr_to_string(excep.bstrDescription));
                    free_bstr(excep.bstrDescription);
                }
                if !excep.bstrHelpFile.is_null() {
                    free_bstr(excep.bstrHelpFile);
                }
            }
            if msg.is_empty() {
                msg = format_hresult(hr);
            }
            Err((hr, msg))
        }
    }

    pub fn get_prop(&self, dispid: DISPID) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_PROPERTYGET, &[])
    }

    pub fn get_prop_args(
        &self,
        dispid: DISPID,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_PROPERTYGET, args)
    }

    pub fn put_prop(&self, dispid: DISPID, value: Variant) -> Result<(), (HRESULT, String)> {
        let _ = self.invoke_raw(dispid, DISPATCH_PROPERTYPUT, &[value])?;
        Ok(())
    }

    pub fn call_method(
        &self,
        dispid: DISPID,
        args: &[Variant],
    ) -> Result<Variant, (HRESULT, String)> {
        self.invoke_raw(dispid, DISPATCH_METHOD, args)
    }

    pub fn get_disp(&self, dispid: DISPID) -> Option<ComDispatch> {
        self.get_prop(dispid).ok().and_then(|v| v.to_dispatch())
    }

    pub fn get_disp_args(&self, dispid: DISPID, args: &[Variant]) -> Option<ComDispatch> {
        self.get_prop_args(dispid, args)
            .ok()
            .and_then(|v| v.to_dispatch())
    }

    pub fn call_disp(&self, dispid: DISPID, args: &[Variant]) -> Option<ComDispatch> {
        self.call_method(dispid, args)
            .ok()
            .and_then(|v| v.to_dispatch())
    }

    pub fn get_bool(&self, dispid: DISPID) -> bool {
        self.get_prop(dispid).map(|v| v.to_bool()).unwrap_or(false)
    }

    pub fn get_i32(&self, dispid: DISPID) -> i32 {
        self.get_prop(dispid).map(|v| v.to_i32()).unwrap_or(0)
    }

    pub fn get_f64(&self, dispid: DISPID) -> f64 {
        self.get_prop(dispid).map(|v| v.to_f64()).unwrap_or(0.0)
    }

    pub fn get_string(&self, dispid: DISPID) -> String {
        self.get_prop(dispid)
            .map(|v| v.to_string_lossy())
            .unwrap_or_default()
    }
}

impl Clone for ComDispatch {
    fn clone(&self) -> Self {
        unsafe {
            com_add_ref(self.ptr.cast());
        }
        Self { ptr: self.ptr }
    }
}

impl Drop for ComDispatch {
    fn drop(&mut self) {
        unsafe {
            com_release(self.ptr.cast());
        }
    }
}

// ============================================================================
// 6. 易语言「对象」（0x00010030）跨平台 (x86/x64) 兼容分配与释放
// ============================================================================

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

/// 临时创建事件回调专用的 `EasyComObjData`（由事件派发结束后立即释放）。
unsafe fn alloc_event_com_object(disp: *mut IDispatch) -> *mut EasyComObjData {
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
unsafe fn free_event_com_object(obj: *mut EasyComObjData) {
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

// ============================================================================
// 7. Excel AppEvents COM 事件接收器（IConnectionPoint + IDispatch）
// ============================================================================

pub struct ExcelEventTarget {
    pub form_id: u32,
    pub unit_id: u32,
    pub hwnd: edk::abi::Handle,
}

#[repr(C)]
struct ExcelEventSinkCom {
    vtbl: *const IDispatchVtbl,
    ref_count: AtomicU32,
    target: ExcelEventTarget,
    detached: Cell<bool>,
}

static EXCEL_EVENT_SINK_VTBL: IDispatchVtbl = IDispatchVtbl {
    base: IUnknownVtbl {
        QueryInterface: sink_query_interface,
        AddRef: sink_add_ref,
        Release: sink_release,
    },
    GetTypeInfoCount: sink_get_type_info_count,
    GetTypeInfo: sink_get_type_info,
    GetIDsOfNames: sink_get_ids_of_names,
    Invoke: sink_invoke,
};

unsafe extern "system" fn sink_query_interface(
    this: *mut c_void,
    riid: *const GUID,
    ppv: *mut *mut c_void,
) -> HRESULT {
    if ppv.is_null() {
        return E_POINTER;
    }
    if riid.is_null() {
        *ppv = ptr::null_mut();
        return E_INVALIDARG;
    }
    let iid = *riid;
    if iid == IID_IUNKNOWN || iid == IID_IDISPATCH || iid == IID_EXCEL_APP_EVENTS {
        *ppv = this;
        sink_add_ref(this);
        S_OK
    } else {
        *ppv = ptr::null_mut();
        E_NOINTERFACE
    }
}

unsafe extern "system" fn sink_add_ref(this: *mut c_void) -> u32 {
    let me = &*(this as *const ExcelEventSinkCom);
    me.ref_count.fetch_add(1, Ordering::Relaxed) + 1
}

unsafe extern "system" fn sink_release(this: *mut c_void) -> u32 {
    let me = &*(this as *const ExcelEventSinkCom);
    let prev = me.ref_count.fetch_sub(1, Ordering::AcqRel);
    if prev == 1 {
        drop(Box::from_raw(this as *mut ExcelEventSinkCom));
        0
    } else {
        prev - 1
    }
}

unsafe extern "system" fn sink_get_type_info_count(_: *mut c_void, pct: *mut u32) -> HRESULT {
    if !pct.is_null() {
        *pct = 0;
    }
    S_OK
}

unsafe extern "system" fn sink_get_type_info(
    _: *mut c_void,
    _: u32,
    _: LCID,
    _: *mut *mut c_void,
) -> HRESULT {
    E_NOTIMPL
}

unsafe extern "system" fn sink_get_ids_of_names(
    _: *mut c_void,
    _: *const GUID,
    _: *mut *mut u16,
    _: u32,
    _: LCID,
    _: *mut DISPID,
) -> HRESULT {
    E_NOTIMPL
}

/// 按 COM `DISPPARAMS` 规范解析逻辑参数序（支持命名参数与反向位置参数）。
unsafe fn unpack_disp_args<'a>(
    params: &'a DISPPARAMS,
    expected: usize,
) -> Option<Vec<&'a RawVariant>> {
    if (params.cArgs as usize) != expected || params.rgvarg.is_null() {
        return None;
    }
    let mut out: Vec<Option<&'a RawVariant>> = vec![None; expected];
    let c_named = params.cNamedArgs as usize;
    let c_args = params.cArgs as usize;

    for i in 0..c_named.min(c_args) {
        if !params.rgdispidNamedArgs.is_null() {
            let idx = *params.rgdispidNamedArgs.add(i) as usize;
            if idx < expected {
                out[idx] = Some(&*params.rgvarg.add(i));
            }
        }
    }
    for i in c_named..c_args {
        let logical = c_args - i - 1;
        if logical < expected {
            out[logical] = Some(&*params.rgvarg.add(i));
        }
    }
    out.into_iter().collect()
}

unsafe fn extract_disp_ptr(v: &RawVariant) -> *mut IDispatch {
    if (v.vt & VT_BYREF) != 0 {
        let base = v.vt & !VT_BYREF;
        if base == VT_DISPATCH && !v.data.byref_disp.is_null() {
            *v.data.byref_disp
        } else if base == VT_VARIANT && !v.data.byref_var.is_null() {
            extract_disp_ptr(&*v.data.byref_var)
        } else {
            ptr::null_mut()
        }
    } else if v.vt == VT_DISPATCH {
        v.data.disp_val
    } else {
        ptr::null_mut()
    }
}

unsafe fn extract_cancel_ptr(v: &RawVariant) -> *mut VARIANT_BOOL {
    if (v.vt & VT_BYREF) != 0 {
        let base = v.vt & !VT_BYREF;
        if base == VT_BOOL {
            return v.data.byref_bool;
        }
        if base == VT_VARIANT && !v.data.byref_var.is_null() {
            return extract_cancel_ptr(&*v.data.byref_var);
        }
    }
    ptr::null_mut()
}

unsafe fn extract_bool_val(v: &RawVariant) -> bool {
    if (v.vt & VT_BYREF) != 0 {
        let base = v.vt & !VT_BYREF;
        if base == VT_BOOL && !v.data.byref_bool.is_null() {
            return *v.data.byref_bool != 0;
        }
        if base == VT_VARIANT && !v.data.byref_var.is_null() {
            return extract_bool_val(&*v.data.byref_var);
        }
        false
    } else if v.vt == VT_BOOL {
        v.data.bool_val != 0
    } else {
        v.data.i32_val != 0
    }
}

unsafe fn dispatch_event_1_disp(target: &ExcelEventTarget, event_index: i32, disp: *mut IDispatch) {
    if disp.is_null() {
        return;
    }
    let mut obj = alloc_event_com_object(disp);
    if obj.is_null() {
        return;
    }
    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 1;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj as *mut *mut EasyComObjData).cast();

    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    free_event_com_object(obj);
}

unsafe fn dispatch_event_disp_cancel(
    target: &ExcelEventTarget,
    event_index: i32,
    disp: *mut IDispatch,
    cancel_ptr: *mut VARIANT_BOOL,
) {
    if disp.is_null() {
        return;
    }
    let mut obj = alloc_event_com_object(disp);
    if obj.is_null() {
        return;
    }
    let mut cancel_e: i32 = if !cancel_ptr.is_null() && *cancel_ptr != 0 {
        1
    } else {
        0
    };

    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 2;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj as *mut *mut EasyComObjData).cast();

    ev.args[1].state = EventArgValueFlag::IS_POINTER;
    ev.args[1].inf.dt_data_type = SDT_BOOL;
    ev.args[1].inf.value.p_bool = &mut cancel_e;

    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    if !cancel_ptr.is_null() {
        *cancel_ptr = if cancel_e != 0 { -1 } else { 0 };
    }
    free_event_com_object(obj);
}

unsafe fn dispatch_event_before_save(
    target: &ExcelEventTarget,
    disp: *mut IDispatch,
    save_as_ui: bool,
    cancel_ptr: *mut VARIANT_BOOL,
) {
    if disp.is_null() {
        return;
    }
    let mut obj = alloc_event_com_object(disp);
    if obj.is_null() {
        return;
    }
    let mut cancel_e: i32 = if !cancel_ptr.is_null() && *cancel_ptr != 0 {
        1
    } else {
        0
    };

    let mut ev = EventNotify2::new(target.form_id, target.unit_id, 4);
    ev.arg_count = 3;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj as *mut *mut EasyComObjData).cast();

    ev.args[1].state = EventArgValueFlag::NONE;
    ev.args[1].inf.dt_data_type = SDT_BOOL;
    ev.args[1].inf.value.bool_val = if save_as_ui { 1 } else { 0 };

    ev.args[2].state = EventArgValueFlag::IS_POINTER;
    ev.args[2].inf.dt_data_type = SDT_BOOL;
    ev.args[2].inf.value.p_bool = &mut cancel_e;

    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    if !cancel_ptr.is_null() {
        *cancel_ptr = if cancel_e != 0 { -1 } else { 0 };
    }
    free_event_com_object(obj);
}

unsafe fn dispatch_event_2_disp(
    target: &ExcelEventTarget,
    event_index: i32,
    wb: *mut IDispatch,
    sh: *mut IDispatch,
) {
    if wb.is_null() || sh.is_null() {
        return;
    }
    let mut obj1 = alloc_event_com_object(wb);
    let mut obj2 = alloc_event_com_object(sh);
    if obj1.is_null() || obj2.is_null() {
        free_event_com_object(obj1);
        free_event_com_object(obj2);
        return;
    }
    let mut ev = EventNotify2::new(target.form_id, target.unit_id, event_index);
    ev.arg_count = 2;
    ev.args[0].state = EventArgValueFlag::IS_POINTER;
    ev.args[0].inf.dt_data_type = SDT_NULL;
    ev.args[0].inf.value.pp_compound_data = (&mut obj1 as *mut *mut EasyComObjData).cast();

    ev.args[1].state = EventArgValueFlag::IS_POINTER;
    ev.args[1].inf.dt_data_type = SDT_NULL;
    ev.args[1].inf.value.pp_compound_data = (&mut obj2 as *mut *mut EasyComObjData).cast();

    if target.hwnd.is_null() || edk::ui::win32::IsWindow(target.hwnd) != 0 {
        let _ = edk::host::fire_unit_event2(&mut ev);
    }
    free_event_com_object(obj1);
    free_event_com_object(obj2);
}

unsafe extern "system" fn sink_invoke(
    this: *mut c_void,
    dispid: DISPID,
    _riid: *const GUID,
    _lcid: LCID,
    _flags: u16,
    params: *mut DISPPARAMS,
    _result: *mut RawVariant,
    _excep: *mut EXCEPINFO,
    _arg_err: *mut u32,
) -> HRESULT {
    let me = &*(this as *const ExcelEventSinkCom);
    if me.detached.get() || params.is_null() {
        return S_OK;
    }
    let params = &*params;

    match dispid {
        0x061F => {
            // WorkbookOpen(Wb) -> 事件 0
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 0, extract_disp_ptr(a[0]));
        }
        0x0620 => {
            // WorkbookActivate(Wb) -> 事件 1
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 1, extract_disp_ptr(a[0]));
        }
        0x0621 => {
            // WorkbookDeactivate(Wb) -> 事件 2
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 2, extract_disp_ptr(a[0]));
        }
        0x0622 => {
            // WorkbookBeforeClose(Wb, *Cancel) -> 事件 3
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_disp_cancel(
                &me.target,
                3,
                extract_disp_ptr(a[0]),
                extract_cancel_ptr(a[1]),
            );
        }
        0x0623 => {
            // WorkbookBeforeSave(Wb, SaveAsUI, *Cancel) -> 事件 4
            let Some(a) = unpack_disp_args(params, 3) else {
                return E_INVALIDARG;
            };
            dispatch_event_before_save(
                &me.target,
                extract_disp_ptr(a[0]),
                extract_bool_val(a[1]),
                extract_cancel_ptr(a[2]),
            );
        }
        0x0624 => {
            // WorkbookBeforePrint(Wb, *Cancel) -> 事件 5
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_disp_cancel(
                &me.target,
                5,
                extract_disp_ptr(a[0]),
                extract_cancel_ptr(a[1]),
            );
        }
        0x0625 => {
            // WorkbookNewSheet(Wb, Sh) -> 事件 6
            let Some(a) = unpack_disp_args(params, 2) else {
                return E_INVALIDARG;
            };
            dispatch_event_2_disp(
                &me.target,
                6,
                extract_disp_ptr(a[0]),
                extract_disp_ptr(a[1]),
            );
        }
        0x0619 => {
            // SheetActivate(Sh) -> 事件 7
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 7, extract_disp_ptr(a[0]));
        }
        0x061A => {
            // SheetDeactivate(Sh) -> 事件 8
            let Some(a) = unpack_disp_args(params, 1) else {
                return E_INVALIDARG;
            };
            dispatch_event_1_disp(&me.target, 8, extract_disp_ptr(a[0]));
        }
        _ => {}
    }
    S_OK
}

/// 持有与 Excel `IConnectionPoint` 的事件订阅，Drop 时自动 `Unadvise` 并释放。
pub struct ExcelEventSubscription {
    sink: *mut ExcelEventSinkCom,
    cp: *mut IConnectionPoint,
    cookie: u32,
}

impl ExcelEventSubscription {
    pub fn attach(source: &ComDispatch, target: ExcelEventTarget) -> Option<Self> {
        unsafe {
            let mut cpc_raw: *mut c_void = ptr::null_mut();
            let hr = ((*(*source.as_raw()).vtbl).base.QueryInterface)(
                source.as_raw().cast(),
                &IID_ICONNECTIONPOINTCONTAINER,
                &mut cpc_raw,
            );
            if hr != S_OK || cpc_raw.is_null() {
                return None;
            }
            let cpc = cpc_raw as *mut IConnectionPointContainer;
            let mut cp: *mut IConnectionPoint = ptr::null_mut();
            let hr = ((*(*cpc).vtbl).FindConnectionPoint)(
                cpc.cast(),
                &IID_EXCEL_APP_EVENTS,
                &mut cp,
            );
            com_release(cpc.cast());
            if hr != S_OK || cp.is_null() {
                return None;
            }

            let sink = Box::into_raw(Box::new(ExcelEventSinkCom {
                vtbl: &EXCEL_EVENT_SINK_VTBL,
                ref_count: AtomicU32::new(1),
                target,
                detached: Cell::new(false),
            }));
            let mut cookie: u32 = 0;
            let hr = ((*(*cp).vtbl).Advise)(cp.cast(), sink.cast(), &mut cookie);
            if hr != S_OK {
                com_release(cp.cast());
                sink_release(sink.cast());
                return None;
            }
            Some(Self { sink, cp, cookie })
        }
    }
}

impl Drop for ExcelEventSubscription {
    fn drop(&mut self) {
        unsafe {
            if !self.sink.is_null() {
                (*self.sink).detached.set(true);
            }
            if !self.cp.is_null() {
                let _ = ((*(*self.cp).vtbl).Unadvise)(self.cp.cast(), self.cookie);
                com_release(self.cp.cast());
                self.cp = ptr::null_mut();
            }
            if !self.sink.is_null() {
                sink_release(self.sink.cast());
                self.sink = ptr::null_mut();
            }
        }
    }
}

// ============================================================================
// 8. MDataInf 数值/文本通用转换辅助
// ============================================================================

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
