//! RAII `Variant` 封装与类型转换。

use core::ffi::c_void;
use core::ptr;

use super::dispatch::ComDispatch;
use super::ffi::*;
use super::ole::{alloc_bstr, bstr_to_string, com_add_ref, ole_api};

pub struct Variant {
    pub(super) raw: RawVariant,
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
