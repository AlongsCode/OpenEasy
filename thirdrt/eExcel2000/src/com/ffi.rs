//! 基础 Win32 / COM 类型、常量与接口 VTable 定义。

use core::ffi::c_void;
use core::ptr;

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
